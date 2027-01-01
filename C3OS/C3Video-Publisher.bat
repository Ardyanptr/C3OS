@echo off
setlocal
pushd "%~dp0" || exit /b 1
python.exe -B "tools\c3video_publisher.py"
set "result=%errorlevel%"
popd
if not "%result%"=="0" pause
exit /b %result%
