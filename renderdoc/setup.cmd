@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup.ps1" %*
set "RMRENDERER_SETUP_EXIT=%ERRORLEVEL%"
if not "%RMRENDERER_SETUP_EXIT%"=="0" pause
exit /b %RMRENDERER_SETUP_EXIT%
