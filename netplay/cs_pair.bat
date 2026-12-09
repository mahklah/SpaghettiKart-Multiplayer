@echo off
rem ============================================================================
rem One click: HOST + CLIENT, both in client-server mode, both on THIS machine.
rem Each game opens its own window (Mario = host, Luigi = client). The host is
rem started first and given a few seconds to bind its port before the client
rem dials 127.0.0.1.
rem
rem Both instances are launched THROUGH host_cs.bat / client_cs.bat rather than
rem by repeating their command lines here: those two carry the sync step and the
rem "run from the instance folder" rule, and this way there is one place to fix
rem when a launch flag changes. (An early copy of this file re-implemented the
rem exe lines with nested quotes and lost their redirection.)
rem
rem Logs: host_cs.log and client_cs.log next to this file. Close the game
rem windows when done; if one refuses to close:  taskkill /im Spaghettify.exe /f
rem ============================================================================
echo [netplay] launching HOST then CLIENT, both client-server, logs in this folder.
start "SpaghettiKart HOST (cs)"   cmd /c ""%~dp0host_cs.bat""
rem Give the host a moment to bind the port before the client connects.
ping /n 6 127.0.0.1 >nul
start "SpaghettiKart CLIENT (cs)" cmd /c ""%~dp0client_cs.bat""
echo [netplay] both launched. Pick the track and start the race from the HOST window.
exit /b 0
