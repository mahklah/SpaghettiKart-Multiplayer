Netplay test launchers
======================

Each launcher syncs its own instance folder (./host or ./client: executable,
asset archives, and config.yml) and starts the game from that folder.

Same PC, one click:
    pair.bat
This starts host.bat first, then client.bat with 127.0.0.1 explicitly.

Separate instances on one PC:
    host.bat
    client.bat 127.0.0.1

Two PCs:
    host.bat                         on the host PC
    client.bat <host-PC-LAN-IP>      on the client PC

The ordinary client.bat default is 192.168.1.1, as requested. If that address is
your router rather than the host PC, pass the host PC's actual LAN IP instead.
Use 127.0.0.1 only for two instances on the same PC. Both peers need the same
build and protocol version.

Stale binaries: close both game windows before relaunching. The launchers copy
from c:\AI\Games\SpaghettiKart; edit SK_ROOT in common.bat if that location moves.
If a change seems missing, compare the build and instance executable timestamps.

Logs:
    netplay\host\logs\Spaghetti Kart.log
    netplay\client\logs\Spaghetti Kart.log

The test launchers enable --puppetdebug. Instance folders keep independent
settings; delete ./host and ./client to force a clean resync.
