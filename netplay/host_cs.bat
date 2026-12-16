@echo off
rem HOST, client-server mode (the host simulates EVERY kart, guests' own included).
rem Machine A. Start this first, then client_cs.bat <this machine's IP> on machine B.
rem Mode is pinned here (--cs) - client-server is a test-only override now; classic
rem is the shipping multiplayer mode. Race pacing is fixed by the game (60 logic
rem steps/s on every machine), so no --60hz pin is needed.
call "%~dp0common.bat" sync "%~dp0host" || exit /b 1
echo [netplay] HOST, client-server ON.  Log: %~dp0host\logs\Spaghetti Kart.log
rem cd into the instance: the game resolves its .o2r archives from the CWD.
pushd "%SK_DIR%"
"%SK_DIR_EXE%" --host --cs --puppetdebug
popd
