@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0capture-run.ps1" %*
set "RMRENDERER_CAPTURE_EXIT=%ERRORLEVEL%"
if not "%RMRENDERER_CAPTURE_EXIT%"=="0" pause
exit /b %RMRENDERER_CAPTURE_EXIT%
