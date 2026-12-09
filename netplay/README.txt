Netplay test launchers - the ONLY supported way to start a test session
=======================================================================

Double-click one of these. Each one first syncs its own instance folder
(./host or ./client: exe + mk64.o2r + spaghetti.o2r + config.yml, only what
changed since last time) and then launches with the mode PINNED on the command
line, so a stale menu checkbox can never decide what a run does. The in-game
"Netplay Client-Server" checkbox is irrelevant for these launches - ignore it.

One click, both games on THIS machine (host first, client 2 s later):
    classic_pair.bat     -> RECOMMENDED. host_classic + client_classic, no typing.
                            Each machine simulates its own kart, so steering is
                            local, while the host stays authoritative for item
                            rolls, ranks and race end.
    cs_pair.bat          -> host_cs.bat + client_cs.bat, in order. One machine
                            simulates every kart, so a guest's own steering is a
                            round trip late. Strict agreement, worse feel: use it
                            only to compare against classic.

Two instances on ONE machine, if you prefer to start them separately:
    host_classic.bat     -> netplay\host    (Mario, classic)
    client_classic.bat   -> netplay\client  (Luigi, joins 127.0.0.1)
    host_cs.bat          -> netplay\host    (Mario, client-server ON)
    client_cs.bat        -> netplay\client  (Luigi, joins 127.0.0.1)

Frame rate: while a net race runs, each instance raises itself to 60 fps at one
logic tick per frame (same game speed as the 30 fps x two ticks it would use
otherwise, but twice as many network sends and remote-kart updates). A machine
already set to 60+ is left as configured.

  WHERE: Settings -> Graphics, "Netplay Race Frame Rate" checkbox, right under
  the "Current FPS" slider, ON by default. The four bats above pass --60hz, so
  from a launcher the menu checkbox does NOT decide it - the command line does,
  which is deliberate (a tick left over in ONE instance's config from an earlier
  comparison run would otherwise silently change what BOTH machines experience).
  To compare against the old 30 fps x 2 ticks behaviour, edit --60hz to --no60hz
  in BOTH bats of the pair - asymmetric pacing makes the comparison meaningless.
  Proof it is working, in the game itself: during a net race that slider reads
  "Current FPS: 30 - a net race is running it at 60". Offline it stays plain.
  Your own FPS setting is never modified - the race simply runs higher while it
  lasts, which is why nothing about your saved settings appears to change.
  Proof in the log: "[Net] netplay pacing: 30 fps x 2 ticks -> 60 fps x 1 tick",
  plus "[net] race frame pacing ON (launcher-pinned for this run)" at startup.
  Caveat: if a PC cannot hold 60 fps the race would run slow, so the feature
  switches itself off after two slow 2-second windows and logs "[Net] pacing
  backed off: only N fps achieved". That is most likely when BOTH instances share
  one machine - on two real machines it should not trigger.

NOTE ON STALE BINARIES: a change that "does not appear" is usually an instance
still running an older exe. The bats copy the exe from c:\AI\Games\SpaghettiKart
before every launch, but a game window that is still OPEN holds its own exe
locked - common.bat then prints "[netplay] exe copy failed" and gives up. So:
close BOTH game windows, relaunch, and if a change still seems missing compare
timestamps - all three must match:
  dir /t:w build\x64\Release\Spaghettify.exe netplay\host\Spaghettify.exe netplay\client\Spaghettify.exe
Remember too that the frame-rate change is deliberately invisible in settings:
your own FPS value is never rewritten. Read the in-race slider instead.

Two machines: copy this whole netplay folder to the other PC (it carries its
own exe and assets, nothing else is needed) and run there instead:
    host_cs.bat                    on machine A
    client_cs.bat  <A's IP>        on machine B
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
  * --puppetdebug is on in the _cs bats: every 250 ms each machine logs, per
    network kart, distance/angle from the camera, interpolation error and the
    AGE of the newest snapshot. For your OWN kart on a client-server client a
    growing age means the host's poses for it are not arriving.
  * Instance folders are self-contained and keep their own config.yml, so the
    two machines' settings can't leak into each other. Delete ./host and
    ./client to force a clean re-sync.
