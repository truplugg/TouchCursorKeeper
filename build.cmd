@echo off
rem Builds TouchCursorKeeper.exe. Needs only Zig (https://ziglang.org/download/), no Visual Studio.
rem Usage: build.cmd [path\to\zig.exe]
setlocal
set "ZIG=%~1"
if "%ZIG%"=="" set "ZIG=zig"
cd /d "%~dp0src"
"%ZIG%" rc TouchCursorKeeper.rc TouchCursorKeeper.res || exit /b 1
"%ZIG%" cc -target x86_64-windows-gnu -c -Os -fno-sanitize=all -fno-builtin -fno-stack-protector -Wall TouchCursorKeeper.c -o TouchCursorKeeper.obj || exit /b 1
"%ZIG%" cc -target x86_64-windows-gnu -s -nostdlib -Wl,--subsystem,windows -Wl,-e,Entry TouchCursorKeeper.obj TouchCursorKeeper.res -o ..\TouchCursorKeeper.exe -lkernel32 -luser32 -lshell32 -ladvapi32 || exit /b 1
del TouchCursorKeeper.res TouchCursorKeeper.obj
echo Built TouchCursorKeeper.exe
