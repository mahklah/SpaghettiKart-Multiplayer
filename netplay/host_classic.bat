@echo off
rem HOST, classic netplay - the pairing that already works today: each machine
rem simulates its own kart, so steering is local, while the host stays
rem authoritative for items, ranks and race end.
rem
rem --60hz: leave the RACE frame pacing ON. The setting is persisted in config.yml
rem (gNetNetplay60Hz, saved when the menu checkbox is toggled); this flag only pins
rem it, so a launcher can no longer silently disagree with the menu.
rem It must be identical on BOTH bats - asymmetric pacing means asymmetric sim rates,
rem and nothing in the netcode re-syncs unequal logic rates mid-race.
rem
rem Earlier this pair passed --no60hz because it doubled as the SINGLE-PC pair, where
rem two windows split one refresh and 60 fps cannot be met. That reasoning does not
rem apply to the two-machine netplay this pair is actually used for, and the pin was
rem overwriting the menu checkbox to OFF on every launch. The pacing still backs off
rem by itself on a machine that cannot hold 60 fps (it logs "pacing backed off"), so
rem the flag is a preference, not a promise - keep the pair symmetric.
call "%~dp0common.bat" sync "%~dp0host" || exit /b 1
echo [netplay] HOST, classic.  Log: %~dp0host\logs\Spaghetti Kart.log
pushd "%SK_DIR%"
rem --puppetdebug is on for the classic pair too, not just client-server: it is the
rem only thing that reports a remote kart's snapshot AGE and whether the render pass
rem currently has it inside the camera cull cone, which is what a "the other kart
rem vanished" report has to be measured against. One line per remote kart per 250 ms.
"%SK_DIR_EXE%" --host --name Mario --classic --60hz --puppetdebug
popd
