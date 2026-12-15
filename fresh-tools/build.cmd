@echo off
setlocal
echo This LOCAL test build downloads and compiles dependencies.
echo Only use a dedicated checkout with dedicated sibling Libraries and ThirdParty folders.
choice /M "Start now"
if errorlevel 2 exit /b 1
python "%~dp0build_windows.py" build --jobs 2
set "rc=%errorlevel%"
pause
exit /b %rc%
