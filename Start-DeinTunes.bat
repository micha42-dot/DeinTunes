@echo off
setlocal
cd /d "%~dp0"
start "" wscript.exe "%~dp0Start-DeinTunes.vbs"
exit /b

