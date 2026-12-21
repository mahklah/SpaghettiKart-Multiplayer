@echo off
rem ============================================================================
rem One click: HOST + CLIENT, both on THIS machine.
rem Each machine simulates its own kart at full framerate, so steering is local,
rem and the host stays authoritative only for items, ranks and race end.
rem
rem Each game opens its own window (Mario = host, Luigi = client). The host is
rem started first and given a few seconds to bind its port before the client
rem dials 127.0.0.1.
rem
rem Both instances are launched THROUGH host.bat / client.bat
rem rather than by repeating their command lines here: those two carry the sync
rem step and the "run from the instance folder" rule, and this way there is one
rem place to fix when a launch flag changes.
rem
rem Race pacing is FIXED by the game while a net race runs: every machine pins
rem itself to 60 logic steps per second (60 fps x 1 tick, or 30 fps x 2 ticks as
rem a fallback), ignoring local FPS settings. There is no per-instance toggle.
rem Note both windows share this PC; the fallback still keeps 60 logic steps/s.
rem
rem Logs: netplay\host\logs and netplay\client\logs. Close the
rem game windows when done; if one refuses to close:
rem   taskkill /im Spaghettify.exe /f
rem ============================================================================
echo [netplay] launching HOST then CLIENT, logs in the instance folders.
start "SpaghettiKart HOST"   cmd /c ""%~dp0host.bat""
rem Give the host a moment to bind the port before the client connects.
ping /n 6 127.0.0.1 >nul
start "SpaghettiKart CLIENT" cmd /c ""%~dp0client.bat""
echo [netplay] both launched. Pick the track and start the race from the HOST window.
exit /b 0
