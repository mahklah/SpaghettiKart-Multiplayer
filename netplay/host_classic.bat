@echo off
rem HOST, classic netplay - the pairing that already works today: each machine
rem simulates its own kart, so steering is local, while the host stays
rem authoritative for items, ranks and race end.
rem
rem Race pacing is FIXED by the game, not by a flag: while a net race runs every
rem machine pins itself to 60 logic steps/s (60 fps x 1 tick, or 30 fps x 2 ticks
rem as a fallback), ignoring the local FPS/vsync/refresh-rate settings. There is
rem no --60hz/--no60hz pin any more (the flag is accepted but inert).
call "%~dp0common.bat" sync "%~dp0host" || exit /b 1
echo [netplay] HOST, classic.  Log: %~dp0host\logs\Spaghetti Kart.log
pushd "%SK_DIR%"
rem --puppetdebug is on for the classic pair: it reports each remote kart's
rem snapshot AGE, draw state and cone geometry. One line per remote kart per tick.
"%SK_DIR_EXE%" --host --classic --puppetdebug
popd
