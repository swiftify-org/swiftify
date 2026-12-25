@echo off
rem Swiftify, a spotify player for desktop
rem Copyright (C) 2026  shred0s
rem
rem This program is free software: you can redistribute it and/or modify
rem it under the terms of the GNU General Public License as published by
rem the Free Software Foundation, either version 3 of the License, or
rem (at your option) any later version.
rem
rem This program is distributed in the hope that it will be useful,
rem but WITHOUT ANY WARRANTY; without even the implied warranty of
rem MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
rem GNU General Public License for more details.
rem
rem You should have received a copy of the GNU General Public License
rem along with this program.  If not, see <https://www.gnu.org/licenses/>.

setlocal EnableExtensions
title Swiftify (Logging Mode)

set "APP_EXE=%~dp0bin\swiftify.exe"
if not exist "%APP_EXE%" set "APP_EXE=%~dp0swiftify.exe"
if not exist "%APP_EXE%" (
    echo Could not find swiftify.exe next to this script or in bin\.
    echo.
    pause
    exit /b 1
)

set "LOG_DIR=%LOCALAPPDATA%\Swiftify\logs"
set "LOG_FILE=%LOG_DIR%\swiftify.log"

tasklist /FI "IMAGENAME eq swiftify.exe" /NH 2>nul | find /I "swiftify.exe" >nul
if not errorlevel 1 (
    echo Swiftify is already running ^(it may be minimized in the system tray^).
    echo Quit the running Swiftify instance first so a fresh logged session can start.
    echo.
    choice /C YN /M "Close the running Swiftify instance now and continue"
    if errorlevel 2 (
        echo Cancelled. Quit Swiftify from the system tray and run this script again.
        echo.
        pause
        exit /b 1
    )
    taskkill /IM swiftify.exe >nul 2>&1
    timeout /t 2 /nobreak >nul
    tasklist /FI "IMAGENAME eq swiftify.exe" /NH 2>nul | find /I "swiftify.exe" >nul
    if not errorlevel 1 (
        taskkill /F /IM swiftify.exe >nul 2>&1
        timeout /t 1 /nobreak >nul
    )
    echo.
)

set "SWIFTIFY_LOG=1"
echo Starting Swiftify with logging enabled...
echo Log file: %LOG_FILE%
echo Close Swiftify (or reproduce the crash) to finish.
echo ============================================================
echo.

"%APP_EXE%" --log %*
set "EXIT_CODE=%ERRORLEVEL%"

echo.
echo ============================================================
if "%EXIT_CODE%"=="0" (
    echo Swiftify exited normally ^(exit code 0^).
) else (
    echo Swiftify exited with error / crash code %EXIT_CODE%.
)

if exist "%LOG_FILE%" (
    echo Log file saved to:
    echo   %LOG_FILE%
    echo.
    choice /C YN /M "Open the logs folder in Explorer"
    if errorlevel 1 if not errorlevel 2 (
        start "" explorer.exe /select,"%LOG_FILE%"
    )
) else (
    echo No log file was created at:
    echo   %LOG_FILE%
    echo If Swiftify crashed before starting up, copy any error shown above.
    echo.
    pause
)

endlocal & exit /b %EXIT_CODE%
