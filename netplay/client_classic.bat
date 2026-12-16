@echo off
rem CLIENT (guest), classic netplay - the known-good pairing with host_classic.bat.
rem Usage:  client_classic.bat                (joins 127.0.0.1, both copies here)
rem         client_classic.bat 192.168.1.23
rem Race pacing is FIXED by the game while a net race runs (60 logic steps/s on
rem every machine: 60 fps x 1 tick, or 30 fps x 2 ticks as a fallback), so both
rem sides run equal rates regardless of local FPS settings. No --60hz pin needed.
call "%~dp0common.bat" sync "%~dp0client" || exit /b 1
set "HOSTIP=%~1"
if "%HOSTIP%"=="" set "HOSTIP=127.0.0.1"
echo [netplay] CLIENT, classic, joining %HOSTIP%.  Log: %~dp0client\logs\Spaghetti Kart.log
pushd "%SK_DIR%"
"%SK_DIR_EXE%" --join %HOSTIP% --classic --puppetdebug
popd
