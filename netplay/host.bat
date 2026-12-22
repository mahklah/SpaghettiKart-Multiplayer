@echo off
rem HOST, netplay - each machine simulates its own kart, so steering is local,
rem while the host stays authoritative for items, ranks and race end.
call "%~dp0common.bat" sync "%~dp0host" || exit /b 1
echo [netplay] HOST.  Log: %~dp0host\logs\Spaghetti Kart.log
pushd "%SK_DIR%"
rem Enable puppet diagnostics for this test instance.
"%SK_DIR_EXE%" --host --puppetdebug
popd
