@echo off
rem CLIENT (guest), classic netplay - the known-good pairing with host_classic.bat.
rem Usage:  client_classic.bat                (joins 127.0.0.1, both copies here)
rem         client_classic.bat 192.168.1.23
rem --60hz: MUST match host_classic.bat. See the note there. The reason this is a
rem symmetry requirement and not a preference: the simulation advances once per
rem RENDERED frame (push_frame -> thread5_iteration -> process_game_tick x gTickLogic,
rem with no fixed-timestep accumulator), so if one machine paces to 60 fps x 1 tick
rem and the other sits at 30 fps x 2, they are still equal, but 60x1 vs 30x2 with one
rem machine MISSING frames is not - unequal logic rates diverge for the whole race and
rem nothing in the netcode brings them back together. The setting itself is saved to
rem config.yml; this flag pins it so a launcher cannot disagree with the menu.
call "%~dp0common.bat" sync "%~dp0client" || exit /b 1
set "HOSTIP=%~1"
if "%HOSTIP%"=="" set "HOSTIP=127.0.0.1"
echo [netplay] CLIENT, classic, joining %HOSTIP%.  Log: %~dp0client\logs\Spaghetti Kart.log
pushd "%SK_DIR%"
"%SK_DIR_EXE%" --join %HOSTIP% --name Luigi --classic --60hz --puppetdebug
popd
