@echo off
rem CLIENT (guest), netplay - the pairing with host.bat.
rem Usage:  client.bat                 (joins 192.168.1.1 by default)
rem         client.bat <host-IP>       (override; use 127.0.0.1 on this PC)
call "%~dp0common.bat" sync "%~dp0client" || exit /b 1
set "HOSTIP=%~1"
if "%HOSTIP%"=="" set "HOSTIP=192.168.1.1"
echo [netplay] CLIENT, joining %HOSTIP%.  Log: %~dp0client\logs\Spaghetti Kart.log
pushd "%SK_DIR%"
"%SK_DIR_EXE%" --join %HOSTIP% --puppetdebug
popd
