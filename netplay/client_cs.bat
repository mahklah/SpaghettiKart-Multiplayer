@echo off
rem CLIENT (guest), client-server mode. Instance folder: netplay\client
rem Usage:  client_cs.bat                     (joins 127.0.0.1 - both copies on
rem                                            THIS machine, the usual test setup)
rem         client_cs.bat 192.168.1.23        (joins the host on ANOTHER machine)
rem --60hz pins the race frame pacing; keep it identical to host_cs.bat.
call "%~dp0common.bat" sync "%~dp0client" || exit /b 1
set "HOSTIP=%~1"
if "%HOSTIP%"=="" set "HOSTIP=127.0.0.1"
echo [netplay] CLIENT, client-server ON, joining %HOSTIP%.  Log: %~dp0client\logs\Spaghetti Kart.log
pushd "%SK_DIR%"
"%SK_DIR_EXE%" --join %HOSTIP% --name Luigi --cs --puppetdebug --60hz
popd
