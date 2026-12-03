@echo off
setlocal
if not exist "%~dp0tools\python\python.exe" goto setup
if not exist "%~dp0tools\python\python313.dll" goto setup
if not exist "%~dp0tools\python\python313.zip" goto setup
if not exist "%~dp0tools\python\python313._pth" goto setup
if not exist "%~dp0tools\w64devkit-x64.7z.exe" goto setup
goto host

:setup
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup-tools.ps1"
if errorlevel 1 exit /b 1

:host
"%~dp0tools\python\python.exe" -B -X utf8 -u "%~dp0host.py" %*
exit /b %ERRORLEVEL%
