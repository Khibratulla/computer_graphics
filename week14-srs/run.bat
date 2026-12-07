@echo off
setlocal
cd /d "%~dp0"
if exist "app\week14-srs.exe" (
    "app\week14-srs.exe"
    if errorlevel 1 goto fail
    exit /b 0
)
cmake -S . -B build -A x64
if errorlevel 1 goto fail
cmake --build build --config Release
if errorlevel 1 goto fail
"build\Release\week14-srs.exe"
if errorlevel 1 goto fail
exit /b 0
:fail
echo Build or launch failed. See the message above.
pause
exit /b 1
