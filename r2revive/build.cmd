@echo off
setlocal
rem Build R2Revive (Northstar.dll + NorthstarLauncher.exe) with VS 2022's MSVC, CMake and Ninja.
rem Output: <repo>\build\game

set "REPO=%~dp0.."
set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"

if not exist "%VCVARS%" (
    echo [R2Revive] vcvars64.bat not found: "%VCVARS%"
    exit /b 1
)
call "%VCVARS%" >nul || exit /b 1
cd /d "%REPO%" || exit /b 1

if not exist build\build.ninja (
    cmake . -G Ninja -B build -DCMAKE_BUILD_TYPE=Release || exit /b 2
)
cmake --build build || exit /b 3

echo [R2Revive] build OK: "%CD%\build\game"
