@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem
rem rekordbox 6 only starts talking to the DDJ-RZX emulator (the PDJ-Netsearch
rem handshake and the six screen TCP ports "Launch DDJ-RZX Emulator.bat"'s
rem relay bridges into QEMU) once Windows reports a network adapter named
rem exactly "DDJ-RZX" - normally created by the real unit's USB-Ethernet
rem gadget, which this project's USB-IP emulation does not yet expose. This
rem injects a fake one with Frida and forces rekordbox to start, the same
rem way the RE project's own notes first got this working (a stopgap -
rem exposing the real USB device properly is tracked as future work).
rem
rem Start the emulator and rekordbox 6 first, THEN run this. It stays
rem attached until rekordbox closes, or this window is closed.
rem
rem Targets rekordbox 6.8.8's exact code addresses: a different rekordbox
rem build needs new ones re-derived the same way (see tools/rb6_frida_attach.py).
rem
rem KNOWN ISSUES (not fixed, use at your own risk - see
rem tools/rb6_frida_attach.py's own docstring for the full list):
rem   - Crashes rekordbox if it reaches the side screens (center screen
rem     alone has been seen working).
rem   - USB-MIDI control does not come up through this path.
rem VirtualDJ needs none of this and is the fully-supported, tested path.

setlocal
cd /d "%~dp0"

tasklist /FI "IMAGENAME eq rekordbox.exe" 2>NUL | find /I "rekordbox.exe" >NUL
if errorlevel 1 (
    echo rekordbox.exe is not running - start it first, then run this again.
    pause
    exit /b 1
)

set "PY="
where python >NUL 2>NUL && set "PY=python"
if "%PY%"=="" if exist "%LOCALAPPDATA%\Programs\Python\Python312\python.exe" set "PY=%LOCALAPPDATA%\Programs\Python\Python312\python.exe"
if "%PY%"=="" (
    for /d %%D in ("%LOCALAPPDATA%\Programs\Python\Python3*") do if exist "%%D\python.exe" set "PY=%%D\python.exe"
)
if "%PY%"=="" (
    echo No Python found. Install one from python.org, or add it to PATH.
    pause
    exit /b 1
)

"%PY%" "%~dp0tools\rb6_frida_attach.py"

echo.
echo (Detached from rekordbox.)
pause
