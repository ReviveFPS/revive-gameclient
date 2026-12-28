@echo off
setlocal
rem Install the built R2Revive client into the Titanfall 2 install as its own Northstar profile.
rem Writes only <game>\R2Revive\ and <game>\R2ReviveLauncher.exe; normal launches and TF2VR are untouched.
rem bin\x64_retail\wsock32.dll is deliberately NOT installed: it would make plain Titanfall2.exe load Northstar.

if not defined TF2_DIR set "TF2_DIR=C:\Program Files\EA Games\Titanfall2"
set "BUILD=%~dp0..\build\game"
set "PROFILE=%TF2_DIR%\R2Revive"

if not exist "%TF2_DIR%\Titanfall2.exe" (
    echo [R2Revive] Titanfall 2 not found at "%TF2_DIR%" ^(set TF2_DIR to override^)
    exit /b 1
)
if not exist "%BUILD%\Northstar.dll" (
    echo [R2Revive] nothing built yet, run build.cmd first
    exit /b 1
)
tasklist /fi "imagename eq R2ReviveLauncher.exe" | find /i "R2ReviveLauncher.exe" >nul && (
    echo [R2Revive] R2Revive is running, close the game first
    exit /b 1
)

if not exist "%PROFILE%\mods" mkdir "%PROFILE%\mods" || exit /b 2
copy /y "%BUILD%\Northstar.dll" "%PROFILE%\" >nul || exit /b 3
copy /y "%BUILD%\Northstar.pdb" "%PROFILE%\" >nul || exit /b 3
copy /y "%BUILD%\NorthstarLauncher.exe" "%TF2_DIR%\R2ReviveLauncher.exe" >nul || exit /b 3
rem R2Revive.EA and R2Revive.Stats belong to the launcher's EA profile only: both replace files that R2Revive.Client has too
robocopy "%~dp0mods" "%PROFILE%\mods" /E /XD R2Revive.EA R2Revive.Stats /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 exit /b 3

echo [R2Revive] installed: "%PROFILE%" and "%TF2_DIR%\R2ReviveLauncher.exe"
