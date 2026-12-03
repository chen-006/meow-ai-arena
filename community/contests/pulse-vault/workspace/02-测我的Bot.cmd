@echo off
setlocal
chcp 65001 >nul
if not exist "%~dp0tools\python\python.exe" (
    echo 找不到随包的 Python。请在主持初始化生成的 player 目录运行。
    set "result=1"
    goto finish
)
"%~dp0tools\python\python.exe" -X utf8 -u "%~dp0group_play.py" submission %*
set "result=%ERRORLEVEL%"
:finish
if /i not "%~1"=="--no-open" pause
exit /b %result%
