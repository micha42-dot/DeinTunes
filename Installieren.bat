@echo off
setlocal
cd /d "%~dp0"
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\setup_windows.ps1" %*
set "PODSYNC_EXIT=%errorlevel%"
if not "%PODSYNC_EXIT%"=="0" echo [FEHLER] Einrichtung nicht abgeschlossen. Details stehen oben.
pause
exit /b %PODSYNC_EXIT%
