@echo off
setlocal
title C3OS Update Publisher
pushd "%~dp0" || exit /b 1
set "PYTHONUTF8=1"
set "PYTHONIOENCODING=utf-8:replace"
set "script=publisher_gui.py"
if /i "%~1"=="--cli" set "script=update_publisher.py"
where python.exe >nul 2>&1
if errorlevel 1 (
    py -3 -B "C3OS\tools\%script%"
) else (
    python.exe -B "C3OS\tools\%script%"
)
set "result=%errorlevel%"
popd
if not "%result%"=="0" (
    echo Coba Publis-Update.bat --cli untuk mode terminal.
    pause
)
exit /b %result%
