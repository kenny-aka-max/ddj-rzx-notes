@echo off
rem SPDX-License-Identifier: GPL-2.0-or-later
rem
rem Double-click launcher for boot_ddjrzx.sh. Boots the DDJ-RZX emulation
rem (all three screens, network relay, and USB-IP device identity) in one
rem go - no separate "start networking" step needed, since boot_ddjrzx.sh
rem already starts everything in the right order itself.
rem
rem First run: drag your own firmware .UPD file and key file onto this
rem .bat (in that order), or just double-click it and you will be asked
rem for both paths. The key file's own contents are never written anywhere
rem by this script - only its path is remembered (in ddjrzx_paths.cfg,
rem next to this .bat), so you are not asked again next time. Delete that
rem file, or drag new paths onto this .bat, to use different ones.

setlocal
cd /d "%~dp0"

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

rem A shell command line is built here, in a temp .sh file, rather than
rem passed inline as a `bash -lc "..."` string: cmd.exe's own parser toggles
rem quote-mode on every literal `"` it sees, backslash or not, so a nested
rem `\"` inside an inline string does not survive cmd's own parsing intact.
set "SH=%TEMP%\ddjrzx_launch.sh"
> "%SH%" echo cd "%CD%"
>> "%SH%" echo exec bash ./boot_ddjrzx.sh --firmware "%FIRMWARE%" --key "%KEYFILE%"

"%MSYS_BASH%" -l "%SH%"

echo.
echo (Emulator stopped.)
pause
