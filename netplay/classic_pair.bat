@echo off
rem ============================================================================
rem One click: HOST + CLIENT, both in CLASSIC mode, both on THIS machine.xxx
rem This is the pairing to use for feel: each machine simulates its own kart at
rem full framerate, so steering is local, and the host stays authoritative only
rem for items, ranks and race end. (client-server mode instead puts every kart's
rem physics on the host PC, which costs a guest a full round trip on its own
rem steering - see plans\netcode-architecture.md.)
rem
rem Each game opens its own window (Mario = host, Luigi = client). The host is
rem started first and given a few seconds to bind its port before the client
rem dials 127.0.0.1.
rem
rem Both instances are launched THROUGH host_classic.bat / client_classic.bat
rem rather than by repeating their command lines here: those two carry the sync
rem step and the "run from the instance folder" rule, and this way there is one
rem place to fix when a launch flag changes.
rem
rem Frame pacing: while a net race runs, each instance raises itself to 60 fps at
rem one logic tick per frame (same game speed as the 30 fps x 2 default, twice as
rem many network samples). Turn that off per instance with gNetNetplay60Hz in its
rem config.yml. Note both windows share this PC, so if the machine cannot hold
rem 60 fps, the race runs slower than it would at 30 fps - that is the trade.
rem
rem Logs: host_classic.log and client_classic.log next to this file. Close the
rem game windows when done; if one refuses to close:
rem   taskkill /im Spaghettify.exe /f
rem ============================================================================
echo [netplay] launching HOST then CLIENT, both classic, logs in this folder.
start "SpaghettiKart HOST (classic)"   cmd /c ""%~dp0host_classic.bat""
rem Give the host a moment to bind the port before the client connects.
ping /n 6 127.0.0.1 >nul
start "SpaghettiKart CLIENT (classic)" cmd /c ""%~dp0client_classic.bat""
echo [netplay] both launched. Pick the track and start the race from the HOST window.
exit /b 0
