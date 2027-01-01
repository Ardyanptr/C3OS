@echo off
setlocal
pushd "%~dp0" || exit /b 1
python.exe -B "C3OS\tools\c3video_server.py" %*
set "result=%errorlevel%"
popd
if not "%result%"=="0" pause
exit /b %result%
