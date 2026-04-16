@echo off
REM start-server.bat
REM Launches the modded DayZ dedicated server with @CortexLink loaded.
REM Edit SERVER_ROOT below if your install lives somewhere other than C:\DayZServer.

set "SERVER_ROOT=C:\DayZServer"
set "PROFILES=%SERVER_ROOT%\profiles"
set "MODS=@CommunityFramework;@AIBandits;@CortexLink"

if not exist "%SERVER_ROOT%\DayZServer_x64.exe" (
    echo [cortex] DayZServer_x64.exe not found at %SERVER_ROOT%.
    echo         Edit scripts\start-server.bat and set SERVER_ROOT.
    exit /b 1
)

REM The IPC directory must exist before the mod writes to $profile:CortexLink.
if not exist "%PROFILES%\CortexLink\in"     mkdir "%PROFILES%\CortexLink\in"
if not exist "%PROFILES%\CortexLink\out"    mkdir "%PROFILES%\CortexLink\out"
if not exist "%PROFILES%\CortexLink\agents" mkdir "%PROFILES%\CortexLink\agents"

pushd "%SERVER_ROOT%"
echo [cortex] starting DayZ server on port 2302 with mods: %MODS%
echo [cortex] profile root: %PROFILES%  (ipc_root in cortexlink.json must match %PROFILES%\CortexLink)
DayZServer_x64.exe -config=serverDZ.cfg -port=2302 -profiles=%PROFILES% -mod=%MODS% -dologs -adminlog -netlog -freezecheck
popd
