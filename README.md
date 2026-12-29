<img src="icon.png" width="72" align="right" alt="TouchCursorKeeper icon">

# TouchCursorKeeper

**Stop your touchscreen from stealing the mouse cursor on Windows 10/11.**

[Русская версия ниже](#русский)

You have a normal monitor plus a small touchscreen (Corsair Xeneon Edge, a portable touch monitor, a secondary touch display). Every time you tap the touchscreen, Windows moves the mouse cursor there, and you have to drag it back.

TouchCursorKeeper is a tiny tray utility that fixes this. Touch keeps working, and the cursor stays where you left it.

- Tap, hold and swipe on the touchscreen without losing the cursor on your main monitor
- Move the mouse **while** touching: the finger and the mouse work independently
- You can still use the mouse on the touchscreen
- Puts the cursor on your main monitor at sign-in if Windows leaves it on another one
- Stays out of the way when a game holds the cursor
- About 2.3 MB of private memory, 0% CPU when idle, a 20 KB exe with no dependencies
- No admin rights, no driver, no telemetry, no network access
- Open source, MIT license

## Install

**Option 1.** Download the zip from [Releases](https://github.com/truplugg/TouchCursorKeeper/releases/latest), unpack it and run `Double-click to install.cmd`.

**Option 2.** Paste into PowerShell:

```powershell
irm https://raw.githubusercontent.com/truplugg/TouchCursorKeeper/main/install.ps1 | iex
```

It starts right away and then together with Windows. Look for the yellow arrow icon in the tray (it may be under `^`). The menu lets you pause it, turn autostart off or exit.

The exe is not code-signed, so Windows SmartScreen may warn you. The source is a single C file you can read and build yourself.

## Uninstall

**Settings > Apps > Installed apps > TouchCursorKeeper > Uninstall**, or run `Double-click to uninstall.cmd` from the zip.

This removes the program, its autostart entry and its tray settings. It keeps no other files.

## Known limitations

- The cursor may blink for a moment when you tap. Windows hides it on touch and the utility brings it back.
- In legacy apps that only understand touch as mouse input, the cursor follows your finger **during a swipe** and returns when you lift it.
- It may not work while a window running as administrator is in the foreground (not tested).
- Tested on one setup so far: Windows 11 with a Corsair Xeneon Edge and two regular monitors. Reports about other touchscreens are welcome in [Issues](https://github.com/truplugg/TouchCursorKeeper/issues).

## How it works

1. The process sleeps until the touchscreen sends a Raw Input report. The report arrives before Windows moves the cursor, so the original position is still known.
2. While a finger is down, `ClipCursor` holds the cursor in place, and a temporary low-level mouse hook applies real mouse movement to the original position.
3. If a legacy app needs touch emulated as mouse input, the cursor is released for the click and returned right after it.
4. When the finger is lifted, the hook and the timer are removed and the process goes back to sleep.

## Build

You only need [Zig](https://ziglang.org/download/) as the C compiler (built with 0.17.1), no Visual Studio:

```
build.cmd path\to\zig.exe
```

## FAQ

**Why does my mouse cursor jump to the touchscreen when I tap it?**
Windows has one cursor and moves it to the point you touch. I know of no built-in setting to turn that off without disabling touch.

**Does it disable touch?**
No. Taps, holds and swipes still reach your apps.

**Does it work with several touchscreens?**
It is written to support them, but this has not been tested.

---

## Русский

**Курсор мыши больше не прыгает на сенсорный экран при касании.**

Если рядом с обычным монитором стоит сенсорный (например, Corsair Xeneon Edge), Windows при каждом касании переносит туда курсор, и его приходится возвращать мышкой. TouchCursorKeeper это исправляет: касания работают, а курсор остаётся там, где был.

- Мышь и палец работают независимо, даже одновременно
- Мышкой на сенсорном экране тоже можно пользоваться
- При входе в Windows ставит курсор на основной монитор, если он оказался на другом
- Не мешает, когда курсор держит игра
- Около 2,3 МБ памяти, 0% процессора в покое, 20 КБ на диске
- Без прав администратора, драйверов, телеметрии и доступа в сеть

**Установка.** Скачайте zip из [Releases](https://github.com/truplugg/TouchCursorKeeper/releases/latest), распакуйте и запустите `Double-click to install.cmd`. Или вставьте в PowerShell:

```powershell
irm https://raw.githubusercontent.com/truplugg/TouchCursorKeeper/main/install.ps1 | iex
```

Программа запустится сразу и будет стартовать вместе с Windows. Жёлтый значок со стрелкой появится в трее. Подписи у exe нет, поэтому SmartScreen может показать предупреждение.

**Удаление.** Параметры > Приложения > Установленные приложения > TouchCursorKeeper > Удалить. Программа, автозапуск и настройки значка удаляются полностью.

**Ограничения.** При касании курсор может на мгновение мигнуть. В старых программах, которые понимают касание только как мышь, во время свайпа курсор идёт за пальцем и возвращается, когда палец убран. Пока проверено на одной системе: Windows 11, Corsair Xeneon Edge и два обычных монитора.

---

<sub>Keywords: touchscreen moves mouse cursor, mouse cursor jumps to touch screen, keep cursor position on touch, touch input steals mouse, separate touch and mouse, restore cursor after touch, multi-monitor touchscreen Windows 11, Corsair Xeneon Edge cursor fix, secondary touch display, курсор прыгает на сенсорный экран, курсор перемещается при касании, сенсорный монитор и мышь отдельно</sub>
