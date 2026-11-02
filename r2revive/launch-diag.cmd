@echo off
setlocal
rem Launch R2Revive on official servers with extra matchmaking/network logging.
rem Logs land in <game>\R2Revive\logs\nslog*.txt. The EA app must be running and signed in.
rem   -vanilla             official servers instead of Northstar's
rem   -allowdevcvars       unlocks the engine's hidden debug convars used below
rem   +spewlog_enable 1    send engine console output (disconnect reasons etc.) to the log file
rem   +http_showQueries 1  log Stryder queue/party HTTP queries
rem   +net_showudp_oob 1   log out-of-band (connectionless) UDP packets

if not defined TF2_DIR set "TF2_DIR=C:\Program Files\EA Games\Titanfall2"
if not exist "%TF2_DIR%\R2ReviveLauncher.exe" (
    echo [R2Revive] not installed, run install.cmd first
    exit /b 1
)
cd /d "%TF2_DIR%" || exit /b 1
start "" R2ReviveLauncher.exe -profile=R2Revive -vanilla -allowdevcvars -novid +spewlog_enable 1 +http_showQueries 1 +net_showudp_oob 1
