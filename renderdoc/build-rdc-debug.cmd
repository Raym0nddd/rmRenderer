@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build-rdc-debug.ps1" %*
set "RMRENDERER_BUILD_EXIT=%ERRORLEVEL%"
if not "%RMRENDERER_BUILD_EXIT%"=="0" pause
exit /b %RMRENDERER_BUILD_EXIT%
