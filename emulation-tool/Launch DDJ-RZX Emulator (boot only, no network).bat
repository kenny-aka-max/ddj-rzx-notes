@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem
rem Same as "Launch DDJ-RZX Emulator.bat" but skips the network relay and
rem USB-IP device - just the bare idle boot screen, no VirtualDJ/rekordbox
rem integration. Useful for a quick sanity check without needing usbip-win2
rem installed.

setlocal
cd /d "%~dp0"

rem Shares the same saved paths as "Launch DDJ-RZX Emulator.bat" - see that
rem file for details on ddjrzx_paths.cfg.
set "PATHS_CFG=%~dp0ddjrzx_paths.cfg"
set "FIRMWARE=%~1"
set "KEYFILE=%~2"

if exist "%PATHS_CFG%" (
    for /f "usebackq tokens=1,* delims==" %%A in ("%PATHS_CFG%") do (
        if "%%A"=="FIRMWARE" if "%FIRMWARE%"=="" set "FIRMWARE=%%B"
        if "%%A"=="KEYFILE" if "%KEYFILE%"=="" set "KEYFILE=%%B"
    )
)

if "%FIRMWARE%"=="" (
    set /p FIRMWARE=Path to your own firmware .UPD file:
)
if "%KEYFILE%"=="" (
    set /p KEYFILE=Path to your own AES key file:
)

> "%PATHS_CFG%" echo FIRMWARE=%FIRMWARE%
>> "%PATHS_CFG%" echo KEYFILE=%KEYFILE%

set "MSYS_BASH=C:\msys64\usr\bin\bash.exe"
if not exist "%MSYS_BASH%" (
    echo Could not find MSYS2 at C:\msys64 - see https://www.msys2.org
    pause
    exit /b 1
)

set "SH=%TEMP%\ddjrzx_launch_noNet.sh"
> "%SH%" echo cd "%CD%"
>> "%SH%" echo exec bash ./boot_ddjrzx.sh --firmware "%FIRMWARE%" --key "%KEYFILE%" --no-net --no-usb

"%MSYS_BASH%" -l "%SH%"

echo.
echo (Emulator stopped.)
pause
