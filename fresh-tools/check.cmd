@echo off
setlocal
python "%~dp0build_windows.py" check
set "rc=%errorlevel%"
pause
exit /b %rc%
