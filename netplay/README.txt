Netplay test launchers - the ONLY supported way to start a test session
=======================================================================

Double-click one of these. Each one first syncs its own instance folder
(./host or ./client: exe + mk64.o2r + spaghetti.o2r + config.yml, only what
changed since last time) and then launches with the mode PINNED on the command
line, so a stale menu checkbox can never decide what a run does. Classic is the
shipping multiplayer mode; the client-server experiment is reachable only
through the explicit --cs test override (there is no in-game mode checkbox).

One click, both games on THIS machine (host first, client 2 s later):
    classic_pair.bat     -> RECOMMENDED. host_classic + client_classic, no typing.
                            Each machine simulates its own kart, so steering is
                            local, while the host stays authoritative for item
                            rolls, ranks and race end.
    cs_pair.bat          -> host_cs.bat + client_cs.bat, in order. TEST-ONLY
                            override (--cs). One machine simulates every kart, so
                            a guest's own steering is a round trip late. Strict
                            agreement, worse feel: use it only to compare.

Two instances on ONE machine, if you prefer to start them separately:
    host_classic.bat     -> netplay\host    (host, classic)
    client_classic.bat   -> netplay\client  (guest, joins 127.0.0.1)
    host_cs.bat          -> netplay\host    (host, client-server test override)
    client_cs.bat        -> netplay\client  (guest, joins 127.0.0.1)

FIXED race pacing: while a net race runs, every machine pins itself to exactly
60 logic steps per wall-clock second, regardless of its own Current FPS,
Match Refresh Rate or vsync settings. Normally that is 60 fps x 1 logic tick;
if a machine cannot hold 60 fps it falls back to 30 fps x 2 ticks, which is
still 60 logic steps/s. Your local fps/tick settings are saved and restored
when the race ends. Because the simulation rate is fps x gTickLogic, a
per-machine difference here would desync the race - so there is nothing to
toggle any more (the old "Netplay Race Frame Rate" checkbox and the
--60hz/--no60hz launcher flags are gone; the flags are accepted but inert).
Proof in the log, at race start:
  "[Net] netplay pacing FIXED: 30 fps x 2 ticks -> 60 logic steps/s (60 fps x 1 tick)"
and, if the machine cannot hold the rate:
  "[Net] pacing fallback ... -> 30 fps x 2 ticks (still 60 logic steps/s)"
Both are logged at WARN so they appear in the release log file.

NOTE ON STALE BINARIES: a change that "does not appear" is usually an instance
still running an older exe. The bats copy the exe from c:\AI\Games\SpaghettiKart
before every launch, but a game window that is still OPEN holds its own exe
locked - common.bat then prints "[netplay] exe copy failed" and gives up. So:
close BOTH game windows, relaunch, and if a change still seems missing compare
timestamps - all three must match:
  dir /t:w build\x64\Release\Spaghettify.exe netplay\host\Spaghettify.exe netplay\client\Spaghettify.exe
Remember too that the fixed race pacing is deliberately invisible in settings:
your own FPS value is never rewritten (the race pins the rate by an internal
override and restores it at race end).

Two machines: copy this whole netplay folder to the other PC (it carries its
own exe and assets, nothing else is needed) and run there instead. For the
shipping classic pairing:
    host_classic.bat               on machine A
    client_classic.bat  <A's IP>   on machine B
The client-server test override uses host_cs.bat / client_cs.bat <A's IP>.
Both must run the SAME build; the bats sync from c:\AI\Games\SpaghettiKart, so
edit SK_ROOT in common.bat if that ever moves.

Logs: the game writes its own complete file log, per instance -

    netplay\host\logs\Spaghetti Kart.log      (what the HOST saw)
    netplay\client\logs\Spaghetti Kart.log    (what the CLIENT saw)

Both bats print the path of the log they will use. Send those two files after a
run - between them they usually answer the question before I ask it. (They live
inside the instance folder because the game resolves everything relative to the
current working directory, which the bats set to the instance folder.)

Where to look while testing:
  * The HOST log prints "[NetInput] slot=... stick=(x,y) btn=0x..." whenever the
    client's pad is active. Drive on the CLIENT: those lines must appear with
    moving stick values.
      - no lines at all      -> the client's input never reaches the host
      - lines but no reaction -> the host is not running that kart's physics
        (this was the run-5 bug: the render pass only simulated karts inside the
        host's camera cone; fixed in render_player.c, and the puppetdebug "age"
        below shows it as a frozen pose)
  * --puppetdebug is on in ALL four bats: every logic tick each machine logs,
    per network kart, distance/angle from the camera, interpolation error and
    the AGE of the newest snapshot. For your OWN kart on a client-server client
    a growing age means the host's poses for it are not arriving. The probe's
    cull= column is now always 0: this build has no culling at all.
  * Instance folders are self-contained and keep their own config.yml, so the
    two machines' settings can't leak into each other. Delete ./host and
    ./client to force a clean re-sync.
