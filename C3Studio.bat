@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "PYTHONUTF8=1"
set "PYTHONIOENCODING=utf-8:replace"
where python.exe >nul 2>&1
if errorlevel 1 (
    py -3 -B "C3OS\tools\c3studio.py"
) else (
    python.exe -B "C3OS\tools\c3studio.py"
)
set "result=%errorlevel%"
popd
if not "%result%"=="0" pause
exit /b %result%
