// TouchCursorKeeper: keeps the mouse cursor in place when you tap a touchscreen.
// Plain Win32, no CRT. The process sleeps until the touchscreen sends a report (Raw Input);
// the mouse hook and the timer exist only while a finger is on the screen.
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>

#define APP L"TouchCursorKeeper"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define TICK_MS 30          // timer period, runs only around a touch
#define LIFT_MS 50          // no reports for this long => finger lifted (reports arrive about every 8 ms)
#define SETTLE_TICKS 4      // keep watching ~120 ms longer in case Windows moves the cursor late
#define CLICK_MS 15         // after a click in a legacy app, wait for Windows to deliver it
#define MOUSE_BUSY_MS 150   // the real mouse counts as busy this long after it moved
#define MAX_STEP 300        // a real mouse never travels further than this in one event
#define GAME_CLIP 8         // a cursor confined to a spot this small is held by a game
#define STARTUP_MS 500      // after sign-in: how often to check where Windows put the cursor
#define STARTUP_TICKS 40    // and how many times (20 s, monitors may still be waking up)
#define OWN_INPUT 0x54435552 // marks the mouse events we inject ourselves
#define WM_TRAY (WM_APP + 1)
#define WM_TEST_TOUCH (WM_APP + 2) // simulated touch report, accepted only with /log

static enum { IDLE, TOUCHING, SETTLING } state;
static HWND wnd;
static HHOOK hook;
static HANDLE logFile;
static POINT saved;
static RECT touchRects[8], oldClip, cage;
static int touchCount;
static DWORD lastReport, lastMouse;
static int settle, startupTicks;
static DWORD startupInput;
static HWND game; // the foreground game owns the cursor: stay out of its way
static UINT taskbarCreated;
static BOOL pinned, nudged, enabled = TRUE;
static BOOL emulated, emulatedDown; // Windows is turning this gesture into mouse events (legacy apps)
static NOTIFYICONDATAW nid;

void *memset(void *d, int c, size_t n) { volatile char *p = d; while (n--) *p++ = (char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { volatile char *p = d; const char *q = s; while (n--) *p++ = *q++; return d; }

static int Abs(int v) { return v < 0 ? -v : v; }

static void Log(const char *what, int x, int y)
{
    if (!logFile) return;
    char b[128];
    DWORD n;
    int len = wsprintfA(b, "%u %s %d,%d\r\n", GetTickCount(), what, x, y);
    WriteFile(logFile, b, len, &n, NULL);
}

// ---- touch ----

static BOOL OnTouchMonitor(POINT p)
{
    for (int i = 0; i < touchCount; i++)
        if (PtInRect(&touchRects[i], p)) return TRUE;
    return !touchCount;
}

static void FindTouchMonitors(void)
{
    static POINTER_DEVICE_INFO d[8];
    UINT32 n = 8;
    MONITORINFO mi = { sizeof mi };
    touchCount = 0;
    if (!GetPointerDevices(&n, d)) return;
    for (UINT32 i = 0; i < n && i < 8; i++)
        if (d[i].pointerDeviceType == POINTER_DEVICE_TYPE_TOUCH && GetMonitorInfoW(d[i].monitor, &mi))
            touchRects[touchCount++] = mi.rcMonitor;
}

static int NudgeStep(void)
{
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoW(MonitorFromPoint(saved, MONITOR_DEFAULTTONEAREST), &mi);
    return saved.x > mi.rcMonitor.left ? -1 : 1;
}

// Hold the cursor in a 2x1 px cage so Windows cannot drag it to the finger.
// The second pixel leaves room for the nudge in ShowCursorAgain.
static void Pin(void)
{
    RECT now;
    // An app may confine the cursor to its window, and may change that while we hold it.
    if (GetClipCursor(&now) && (!pinned || !EqualRect(&now, &cage))) oldClip = now;
    pinned = TRUE;
    RECT c = { saved.x, saved.y, saved.x + 2, saved.y + 1 };
    if (NudgeStep() < 0) { c.left--; c.right--; }
    ClipCursor(&c);
    GetClipCursor(&cage);
}

static void Unpin(void)
{
    if (!pinned) return;
    pinned = FALSE;
    RECT now;
    // If the cage is no longer ours, somebody has set or released it since: leave their choice alone.
    if (GetClipCursor(&now) && EqualRect(&now, &cage)) ClipCursor(&oldClip);
}

// A game that aims with the mouse holds the cursor in one spot, or hides it and confines it to its window.
// (Hidden alone is not enough: Windows also hides the cursor while you type.)
static HWND FindGame(void)
{
    CURSORINFO ci = { sizeof ci };
    RECT c;
    if (!GetClipCursor(&c)) return NULL;
    BOOL held = c.right - c.left <= GAME_CLIP && c.bottom - c.top <= GAME_CLIP;
    BOOL confined = c.right - c.left < GetSystemMetrics(SM_CXVIRTUALSCREEN) ||
                    c.bottom - c.top < GetSystemMetrics(SM_CYVIRTUALSCREEN);
    BOOL hidden = GetCursorInfo(&ci) && ci.flags == 0;
    return held || (hidden && confined) ? GetForegroundWindow() : NULL;
}

static BOOL InGame(void)
{
    if (game && GetForegroundWindow() != game) game = NULL; // the tap switched to another window
    return game != NULL;
}

static void SendMouse(DWORD flags, int dx, DWORD data)
{
    INPUT in = { INPUT_MOUSE };
    in.mi.dx = dx;
    in.mi.dwFlags = flags;
    in.mi.mouseData = data;
    in.mi.dwExtraInfo = OWN_INPUT;
    SendInput(1, &in, sizeof in);
}

// Windows hides the cursor after a touch until the mouse moves, so nudge it by a pixel.
static void ShowCursorAgain(void)
{
    CURSORINFO ci = { sizeof ci };
    if (!GetCursorInfo(&ci) || ci.flags != CURSOR_SUPPRESSED) return;
    int d = NudgeStep();
    // Go there and back by different means, otherwise Windows may merge them into "no movement".
    SetCursorPos(saved.x + d, saved.y);
    nudged = TRUE;
    SendMouse(MOUSEEVENTF_MOVE, -d, 0);
}

static void Restore(void)
{
    POINT p;
    if (!GetCursorPos(&p)) return;
    if (p.x != saved.x || p.y != saved.y)
    {
        BOOL near1 = nudged && Abs(p.x - saved.x) <= 2 && Abs(p.y - saved.y) <= 2; // our own nudge
        if (!near1 && !OnTouchMonitor(p)) return; // something other than touch moved the cursor
        SetCursorPos(saved.x, saved.y);
        Log("restore from", p.x, p.y);
    }
    nudged = FALSE;
    if (!InGame()) ShowCursorAgain();
}

static POINT Clamp(POINT p, POINT from)
{
    if (MonitorFromPoint(p, MONITOR_DEFAULTTONULL)) return p;
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoW(MonitorFromPoint(from, MONITOR_DEFAULTTONEAREST), &mi);
    RECT r = mi.rcMonitor;
    if (p.x < r.left) p.x = r.left;
    if (p.x >= r.right) p.x = r.right - 1;
    if (p.y < r.top) p.y = r.top;
    if (p.y >= r.bottom) p.y = r.bottom - 1;
    return p;
}

// The real mouse during a touch: its moves and buttons belong to `saved`, not to the finger.
static LRESULT CALLBACK MouseHook(int code, WPARAM msg, LPARAM l)
{
    MSLLHOOKSTRUCT *e = (MSLLHOOKSTRUCT *)l;
    POINT cur;
    if (code < 0) goto pass;

    if (((DWORD)e->dwExtraInfo & 0xFFFFFF00) == 0xFF515700) // touch signature
    {
        if (!emulated) { Unpin(); Log("emulated gesture", e->pt.x, e->pt.y); } // the click belongs under the finger
        emulated = TRUE;
        if (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN) emulatedDown = TRUE;
        if (msg == WM_LBUTTONUP) SetTimer(wnd, 2, CLICK_MS, NULL);
        // The real mouse is moving and wins. Moves before the press still pass: they aim the click.
        if (msg == WM_MOUSEMOVE && emulatedDown && GetTickCount() - lastMouse < MOUSE_BUSY_MS) return 1;
        // The cage may not have let go in time: put the cursor exactly under the finger for the click.
        if (GetCursorPos(&cur) && (cur.x != e->pt.x || cur.y != e->pt.y) &&
            (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP))
            SetCursorPos(e->pt.x, e->pt.y);
        goto pass;
    }
    if (e->dwExtraInfo == OWN_INPUT || !GetCursorPos(&cur)) goto pass;

    BOOL displaced = (cur.x != saved.x || cur.y != saved.y) && OnTouchMonitor(cur);
    if (msg == WM_MOUSEMOVE)
    {
        lastMouse = GetTickCount();
        if (!displaced)
        {
            saved = Clamp(e->pt, cur);
            if (pinned) Pin();
            goto pass;
        }
        // Windows may have computed the position from the finger or from the old cursor position:
        // use whichever origin is closer and drop implausibly large steps.
        int dx = e->pt.x - cur.x, dy = e->pt.y - cur.y;
        int sx = e->pt.x - saved.x, sy = e->pt.y - saved.y;
        if (Abs(sx) + Abs(sy) < Abs(dx) + Abs(dy)) { dx = sx; dy = sy; }
        if (Abs(dx) + Abs(dy) > MAX_STEP) dx = dy = 0;
        POINT to = { saved.x + dx, saved.y + dy };
        saved = Clamp(to, saved);
        if (pinned) Pin();
        SetCursorPos(saved.x, saved.y);
        ShowCursorAgain();
        return 1;
    }

    DWORD f = msg == WM_LBUTTONDOWN ? MOUSEEVENTF_LEFTDOWN : msg == WM_RBUTTONDOWN ? MOUSEEVENTF_RIGHTDOWN :
              msg == WM_MBUTTONDOWN ? MOUSEEVENTF_MIDDLEDOWN : msg == WM_XBUTTONDOWN ? MOUSEEVENTF_XDOWN :
              msg == WM_MOUSEWHEEL ? MOUSEEVENTF_WHEEL : msg == WM_MOUSEHWHEEL ? MOUSEEVENTF_HWHEEL : 0;
    if (!displaced || !f) goto pass;
    // The click would land under the finger: move the cursor back and repeat the click there.
    SetCursorPos(saved.x, saved.y);
    SendMouse(f, 0, (DWORD)(int)(short)HIWORD(e->mouseData));
    Log("click during touch", saved.x, saved.y);
    return 1;

pass:
    return CallNextHookEx(NULL, code, msg, l);
}

static void Stop(void)
{
    KillTimer(wnd, 1);
    KillTimer(wnd, 2);
    Unpin();
    if (hook) { UnhookWindowsHookEx(hook); hook = NULL; }
    state = IDLE;
    game = NULL;
    Log("idle", saved.x, saved.y);
}

static void Hold(void)
{
    if (!hook) hook = SetWindowsHookExW(WH_MOUSE_LL, MouseHook, GetModuleHandleW(NULL), 0);
    Pin();
}

static void OnTouchReport(void)
{
    lastReport = GetTickCount();
    if (state == TOUCHING)
    {
        if (!hook && !InGame()) Hold();
        if (!emulated) Restore();
        return;
    }

    // The first report arrives before Windows moves the cursor.
    POINT p;
    if (!GetCursorPos(&p)) return;
    if (state == IDLE) { FindTouchMonitors(); game = FindGame(); }
    // Quick second tap: the cursor may still be on the touchscreen, keep the old position.
    if (state == IDLE || !OnTouchMonitor(p)) saved = p;
    state = TOUCHING;
    emulated = emulatedDown = FALSE;
    KillTimer(wnd, 2);
    if (!InGame()) Hold();
    Restore();
    SetTimer(wnd, 1, TICK_MS, NULL);
    Log(game ? "down in game, saved" : "down, saved", saved.x, saved.y);
}

static void OnTimer(void)
{
    if (state == IDLE) return;
    if (state == TOUCHING)
    {
        if (GetTickCount() - lastReport < LIFT_MS) return;
        state = SETTLING;
        settle = 0;
        if (emulated) { emulated = FALSE; Pin(); }
    }
    Restore();
    if (++settle >= SETTLE_TICKS) Stop();
}

// ---- sign-in: Windows may leave the cursor on the touchscreen ----

static DWORD LastInput(void)
{
    LASTINPUTINFO li = { sizeof li };
    GetLastInputInfo(&li);
    return li.dwTime;
}

static void CenterOnPrimary(void)
{
    POINT p, zero = { 0, 0 };
    MONITORINFO mi = { sizeof mi };
    HMONITOR primary = MonitorFromPoint(zero, MONITOR_DEFAULTTOPRIMARY);
    if (!GetCursorPos(&p) || MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST) == primary) return;
    GetMonitorInfoW(primary, &mi);
    SetCursorPos((mi.rcMonitor.left + mi.rcMonitor.right) / 2, (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2);
    Log("startup: moved to the main monitor from", p.x, p.y);
}

// Monitors that wake up late can throw the cursor around again, so watch until the user does something.
static void OnStartupTimer(void)
{
    if (LastInput() != startupInput || state != IDLE || ++startupTicks > STARTUP_TICKS) KillTimer(wnd, 3);
    else CenterOnPrimary();
}

static void Listen(BOOL on)
{
    RAWINPUTDEVICE r = { 0x0D, 0x04, on ? RIDEV_INPUTSINK : RIDEV_REMOVE, on ? wnd : NULL }; // Touch Screen
    BOOL ok = RegisterRawInputDevices(&r, 1, sizeof r);
    Log("listen, ok", on, ok);
}

// ---- tray and autostart ----

static const WCHAR *T(const WCHAR *en, const WCHAR *ru)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN ? ru : en;
}

static void UpdateTray(DWORD action)
{
    lstrcpyW(nid.szTip, enabled ? T(L"TouchCursorKeeper: cursor stays put", L"TouchCursorKeeper: курсор остаётся на месте")
                                  : T(L"TouchCursorKeeper: paused", L"TouchCursorKeeper: пауза"));
    Shell_NotifyIconW(action, &nid);
}

static void ExeCommand(WCHAR *out) // "full path" /startup
{
    out[0] = L'"';
    DWORD n = GetModuleFileNameW(NULL, out + 1, MAX_PATH);
    out[n + 1] = L'"';
    out[n + 2] = 0;
    lstrcatW(out, L" /startup");
}

static BOOL AutoStart(void)
{
    WCHAR cmd[MAX_PATH + 16], val[MAX_PATH + 16];
    DWORD cb = sizeof val;
    ExeCommand(cmd);
    return !RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, APP, RRF_RT_REG_SZ, NULL, val, &cb) && !lstrcmpiW(cmd, val);
}

static void SetAutoStart(BOOL on)
{
    WCHAR cmd[MAX_PATH + 16];
    ExeCommand(cmd);
    if (on) RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, APP, REG_SZ, cmd, (lstrlenW(cmd) + 1) * 2);
    else RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, APP);
}

static void ShowMenu(void)
{
    BOOL autoStart = AutoStart();
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, enabled ? MF_CHECKED : 0, 1, T(L"Enabled", L"Включено"));
    AppendMenuW(m, autoStart ? MF_CHECKED : 0, 2, T(L"Start with Windows", L"Запускать вместе с Windows"));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, 0, 3, T(L"Exit", L"Выход"));
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(wnd);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, wnd, NULL);
    PostMessageW(wnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd == 1)
    {
        enabled = !enabled;
        Listen(enabled);
        if (!enabled) Stop();
        UpdateTray(NIM_MODIFY);
    }
    else if (cmd == 2) SetAutoStart(!autoStart);
    else if (cmd == 3) DestroyWindow(wnd);
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg)
    {
    case WM_INPUT: OnTouchReport(); break; // DefWindowProc frees the input data
    case WM_TEST_TOUCH: if (logFile) OnTouchReport(); return 0;
    case WM_TIMER:
        if (w == 1) OnTimer();
        else if (w == 3) OnStartupTimer();
        else
        {
            KillTimer(wnd, 2); // the legacy app has its click, take the cursor back
            if (state != IDLE && emulated) { emulated = FALSE; Pin(); Restore(); }
        }
        return 0;
    case WM_TRAY:
        if (LOWORD(l) == WM_RBUTTONUP || LOWORD(l) == WM_LBUTTONUP) ShowMenu();
        return 0;
    case WM_DESTROY:
        Stop();
        Shell_NotifyIconW(NIM_DELETE, &nid);
        PostQuitMessage(0);
        return 0;
    }
    if (msg == taskbarCreated && msg) UpdateTray(NIM_ADD); // Explorer restarted
    return DefWindowProcW(h, msg, w, l);
}

// Text after the given switch on the command line, or NULL.
static WCHAR *Switch(const WCHAR *name)
{
    int n = lstrlenW(name);
    for (WCHAR *c = GetCommandLineW(); *c; c++)
        if (*c == L' ' && CompareStringOrdinal(c + 1, n, name, n, TRUE) == CSTR_EQUAL) return c + 1 + n;
    return NULL;
}

void Entry(void)
{
    if (Switch(L"/exit")) // ask the running copy to quit
    {
        PostMessageW(FindWindowW(APP, NULL), WM_CLOSE, 0, 0);
        ExitProcess(0);
    }
    CreateMutexW(NULL, TRUE, L"Local\\TouchCursorKeeper.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) ExitProcess(0);
    WCHAR *log = Switch(L"/log "); // diagnostics: TouchCursorKeeper.exe /log <file>
    if (log)
    {
        HANDLE f = CreateFileW(log, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) logFile = f;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // real pixels

    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = APP;
    RegisterClassW(&wc);
    wnd = CreateWindowExW(0, APP, APP, 0, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    nid.cbSize = sizeof nid;
    nid.hWnd = wnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_TRAY;
    nid.hIcon = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                           GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    UpdateTray(NIM_ADD);
    Listen(TRUE);
    if (Switch(L"/startup"))
    {
        CenterOnPrimary();
        startupInput = LastInput();
        SetTimer(wnd, 3, STARTUP_MS, NULL);
    }
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) DispatchMessageW(&m);
    ExitProcess(0);
}
