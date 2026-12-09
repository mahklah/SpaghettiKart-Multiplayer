@echo off
rem HOST, client-server mode (the host simulates EVERY kart, guests' own included).
rem Machine A. Start this first, then client_cs.bat <this machine's IP> on machine B.
rem Mode is pinned here (--cs); the in-game "Netplay Client-Server" checkbox is
rem irrelevant for launches from these bats. --60hz likewise pins the race frame
rem pacing, so no menu tick can decide it either.
call "%~dp0common.bat" sync "%~dp0host" || exit /b 1
echo [netplay] HOST, client-server ON.  Log: %~dp0host\logs\Spaghetti Kart.log
rem cd into the instance: the game resolves its .o2r archives from the CWD.
pushd "%SK_DIR%"
"%SK_DIR_EXE%" --host --name Mario --cs --puppetdebug --60hz
popd
