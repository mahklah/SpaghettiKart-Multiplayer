@echo off
rem One click: HOST + CLIENT, both on THIS machine.
rem The host is started first; the client explicitly joins loopback so the
rem general 192.168.1.1 default cannot redirect this same-PC pair.
rem Logs: netplay\host\logs and netplay\client\logs.
echo [netplay] launching HOST then CLIENT, logs in the instance folders.
start "SpaghettiKart HOST"   cmd /c ""%~dp0host.bat""
rem Give the host a moment to bind the port before the client connects.
ping /n 6 127.0.0.1 >nul
start "SpaghettiKart CLIENT" cmd /c call "%~dp0client.bat" 127.0.0.1
echo [netplay] both launched. Pick the track and start the race from the HOST window.
exit /b 0
