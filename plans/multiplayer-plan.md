# SpaghettiKart LAN Multiplayer — Plan (revised 2026-11)

## Fixed multiplayer ruleset + no culling (owner decision 2026-12-16)

The owner asked for two things: no N64-era culling on a PC, and multiplayer
settings that cannot cause problems or desync because they differ per machine.
Both are now hardwired in code, not configurable:

- **No culling anywhere.** `gNoCulling`, `gDisableLod` and `gFarFrustrum` are
  gone from code, configs and menus. Every kart's physics runs every frame and
  every existing kart/object/actor is always enqueued/visible; the hardware
  frustum still clips what is genuinely off screen (far plane fixed at 10000 in
  `guPerspectiveF.c`). Highest-detail models are unconditional.
- **FIXED race pacing.** A live net race pins every machine to exactly 60 logic
  steps per wall-clock second: normally 60 fps x 1 tick, with a durable
  30 fps x 2 ticks fallback (still 60/s) if the machine cannot hold 60 fps. Local
  FPS, Match Refresh Rate, vsync and the Tools Game Speed buttons cannot change
  the sim rate while racing; the local dials are saved and restored at race end.
  `gNetNetplay60Hz` and the "Netplay Race Frame Rate" checkbox are gone; the
  `--60hz`/`--no60hz` launcher flags are accepted but inert.
- **FIXED multiplayer feel constants.** Remote puppet follow is a constant 75 %;
  the puppet model-refresh request is unconditional. Those Developer sliders and
  the remote-follow A/B watchdog are gone.
- **ONLY multiplayer model (owner decision 2026-12-21).** Classic netplay is the
  only model. The client-server implementation, `--cs` flag, launchers and wire
  fields were removed; the protocol is version 34.
- **FIXED gameplay ruleset in a net session.** Per-machine gameplay toggles that
  would spawn/alter shared world content are ignored while `NetplaySessionActive()`:
  item boxes always on, thwomps never marty, bomb karts never chase, no harder CPU
  (speed, tables, strategy), no classic-rubberbanding toggle, wall collision stays
  on, moon jump inert, shells fire vanilla (no aim-forward hold), and the
  Kalimari/Toads traffic counts pinned to vanilla defaults (trains 2 / carriages 5
  / tender, 7 of each truck/bus/tanker/car) with the vanilla multiplayer feature
  cuts applied. These remain user options offline only.
- **Fix at the root of the per-machine habits:** every gate lives in one place
  per engine path and reads the existing `NetplaySessionActive()` bridge, so a
  hidden local toggle can no longer make one screen race a different world.

## Cleanup after the name saga (owner request 2026-12-12)

The root-cause fix was one line, but the earlier save-side attempts had left residue.
Now removed/simplified:

- **Empty-name guard** on both fields ([`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp)):
  writing `""` would make the next boot's `HostGame("")` fall through to "Player" -
  the same symptom through a new door.
- **Double config write per keystroke** gone: `NetSession::SetPlayerName` no longer
  writes `gMultiplayer.Name`; persistence belongs to the UI caller that owns the
  CVar, and both callers already save.
- **Dead hook deleted**: `CommitPlayerNameOnMenuLeave` (written against the wrong
  diagnosis) re-read the CVar it had just written and then called `SetPlayerName` on
  every menu close - a spurious `Rename` packet + full `SendLobbySnapshot` per close.
  Declaration, call and include removed.
- Debug `SPDLOG_INFO` lines and the stale on-edit-only comment removed.

Keep: the per-keystroke `CVarSave()` is load-bearing. The exit path calls
`Config::Save()`, not `ConsoleVariable::Save()`; only an explicit `CVarSave()` lands
the CVar map in the JSON.

## READ-BACK bug: launcher boots overwrote the saved name (root cause, 2026-12-12)

THE actual root cause of "still Player after restarting". The save always worked; the
read-back did not. In [`ApplyNetLaunchArgs`](../src/port/Game.cpp) the local
`name` starts as `"Player"` and the `CVarGetString("gMultiplayer.Name", ...)` read sat
INSIDE the `if (!host && !join)` block. The netplay launchers pass `--host`/`--join`
explicitly, so that block never ran: `name` stayed `"Player"`, and the function then
wrote it BACK to the config on every launch - silently destroying the saved name.
Fix: the name read is now unconditional whenever no `--name` flag was given, before
the role branch. Invariant: never write a default over a saved value.

## Name saves the instant it changes, not on any ImGui event (owner report 2026-12-12)

ImGui's commit/deactivation signals proved unreliable for this field (CallbackAlways
fires every frame while ACTIVE, never on deactivation; IsItemDeactivatedAfterEdit did
not fire either), so the typed name never reached the config. Fix: the name fields now
compare the typed buffer to the stored CVar EVERY FRAME and persist + push the moment
they differ - no dependence on ImGui's event semantics at all. This is exactly the
owner's ask: "write it to config as soon as the player [types/leaves]".

## Name field saves on deactivation, not on a wrong callback flag (owner report 2026-12-12)

"Still Player after restarting." Root cause found by reading ImGui source: the
name fields used `ImGuiInputTextFlags_CallbackAlways`, but that flag fires on EVERY
FRAME while the field is ACTIVE (imgui_widgets.cpp: "Callback on each iteration") -
never on deactivation. So the "save on close" never fired; the only save was the
Enter-commit path, and a name typed without Enter was lost. Fixed: both name fields
now save on `ImGui::IsItemDeactivatedAfterEdit()` (the field lost focus AND the text
changed) - the correct deactivation signal - which persists the name and (lobby)
pushes it via SetPlayerName. The unused CallbackAlways helper was removed.

## Name persists at the source: SetPlayerName writes the config (owner report 2026-12-12)

"Both are still called Player after renaming and restarting." Root cause: the
config is only written on explicit CVarSave() calls, and the rename path that
matters - the lobby field - only reached the CVar on Enter or field deactivation.
The single source of truth every rename funnels through is
[`NetSession::SetPlayerName`](../src/engine/network/NetSession.cpp) (lobby field
commit AND the menu-leave commit both call it), so it now writes
`gMultiplayer.Name` and calls CVarSave() itself. The name survives a restart
regardless of which UI path triggered the rename. (Note: the running test
instances were also stale - the launcher syncs the exe only when it changed, so a
relaunch after a rebuild is required for any fix to take effect.)

## Name persists on menu close, not just on Enter (owner report 2026-12-12)

The launchers auto-join at boot, so the only name field the player ever sees is the
LOBBY one - and `ImGui::InputText` only saves on commit (Enter). Closing the menu
(ESC, or the race-start auto-close) without pressing Enter left `gMultiplayer.Name`
at "Player" on both machines. Two fixes:

1. `ImGuiInputTextFlags_CallbackAlways` on both name fields
   ([`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp)) - the field
   writes `gMultiplayer.Name` to the config the moment it loses focus, so a typed
   name survives even if Enter is never pressed.
2. `SK::Net::CommitPlayerNameOnMenuLeave()`
   ([`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp), called from
   [`PortMenu::Draw()`](../src/port/ui/PortMenu.cpp)) - on the menu's visible ->
   hidden edge it re-saves the name and, if a session is live, pushes it via
   `SetPlayerName` so every machine sees it. No-ops when nothing was typed.

## Race start closes the settings menu (owner request 2026-12-12)

The game auto-joins and a race can be armed while the Spaghetti settings menu is
still open, leaving the menu sitting over the race. `NetOverlayWindow::Draw()` now
runs a latched `CloseMenuWhenRaceStarts()` (in
[`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp)) on every frame, BEFORE the
overlay-visibility gate (so it fires even with the netplay HUD toggled off). It
latches on `NetSession::StartSeq()` — the counter that bumps identically on both
machines for every armed race (host `StartRace`, client `HandleStart`) — and calls
`gui->GetMenu()->Hide()` exactly once per armed race. Because the latch only fires
on a NEW `StartSeq`, a player who reopens the menu mid-race is left alone.

## Rename in the lobby (owner request 2026-12-12)

The launcher auto-joins at boot, so the Offline-only "Player name" field is never
reachable once a session is live. A "Your name" field now sits in the LOBBY view
([`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp)): editing it
persists to `gMultiplayer.Name` AND pushes the change to the live session via a new
`Rename` packet (protocol v19). Host updates slot 0 and rebroadcasts; a client sends
the Rename and the host folds it into the roster (`HandleRename`), so every machine
sees the new name without a rejoin. Mirrors the existing `SetCharacter` pattern.

## Player name saves on edit, not just on Host/Join (owner report 2026-12-12)

The Multiplayer menu's "Player name" field only saved via `SavePersistentFields`
when you clicked Host game / Join game. But the netplay launchers auto-start the
session at boot (`ApplyNetLaunchArgs` reads `gMultiplayer.Name`), so a name typed
in the menu was never written before the auto-started session read it - it stayed
at the "Player" default. Fix: the `InputText` now saves on EDIT
(`CVarSetString` + `CVarSave`), so whatever is typed persists immediately and the
launcher's auto-start picks it up. Combined with dropping the hardcoded `--name`
from the bats, the name now sticks.

## Launcher scripts no longer force a player name (owner report 2026-12-12)

The original four netplay launcher bats hardcoded `--name Mario` / `--name Luigi`.
`ApplyNetLaunchArgs` lets a command-line `--name` override the saved
`gMultiplayer.Name` and then writes it back to the config, so every launch from a
bat reset the player's chosen name to Mario/Luigi. Fix: all four bats
(`host_cs.bat`, `client_cs.bat`, `host_classic.bat`, `client_classic.bat`) dropped
the `--name` flag, so the saved name from the Multiplayer menu is used. An explicit
`--name` on the command line still overrides, for anyone who wants it.

The two client-server bats named above were removed on 2026-12-21; only the classic
bats remain.

## Debug lap-skip cheats inert during netplay (owner request 2026-12-12)

The D-pad lap-skip debug cheats (Up = P1, Right = P1+P2, Down = all players;
[`race_logic.c`](../src/racing/race_logic.c) `func_8028F970`) write
`gLapCountByPlayerId` directly on the local machine. Triggered mid-net-race they
would desync the lap counts between machines. They are now gated behind
`!NetplaySessionActive()`, so Debug Mode can stay on for its logging while the
cheats cannot fire during a net session. Offline they work exactly as before.

## Pause does not survive into a new race (owner report 2026-12-12)

A pause that is still active when a new race is set up (netplay: the host paused,
then started/restarted the race) used to persist INTO the new race: `gIsGamePaused`
stayed set, the pause screen kept drawing and the race never ran - "stuck in the
pause screen after starting a new game", on both host and client. Fix in
[`setup_race`](../src/code_800029B0.c): if a pause is active when the race is set
up, clear it with the engine's own resume sequence (`gIsGamePaused = 0` +
`func_800C9F90(0)`) and reset the pause menu item's state. Every fresh race now
starts unpaused.

## Pause menu restricted during netplay (owner request 2026-12-12)

While a net session is live, the pause menu keeps ONLY "CONTINUE GAME" — the other
entries (course change, driver change, quit, ...) are not drawn, the cursor cannot
reach them, and the confirm handler refuses them. A banner in the menu reads
"NETPLAY: ONLY CONTINUE IS ALLOWED / PRESS ESCAPE, THEN OPEN THE MULTIPLAYER
OVERLAY MENU". Implemented in [`menu_items.c`](../src/menu_items.c) via
`NetPauseResumeOnly()` (gates `render_pause_menu_versus`, the cursor-down bound in
`func_800ADF48`, and the confirm branch). Offline the full menu is unchanged.

While a net session is live, the pause menu's non-resume options (change course,
change kart, and every other option that would rip the race out from under the
other machines) are disabled in [`menu_items.c`](../src/menu_items.c) `func_800ADF48`:
the confirm branch only fires when `!NetplaySessionActive()`, so only "resume"
works during a net race. Offline the full pause menu behaves exactly as before.
Guests already could not navigate the pause menu at all (the existing
`NetIsGuestClient()` guard); this closes the host side of the same hole.

## Host-lost recovery (owner request 2026-12-12)

When the host leaves mid-race or mid-menu, the client is now put back on the MAIN
MENU with the multiplayer page open, so the next session is one click away:

- **Game side** ([`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp), Tick): on
  the disconnect notice (stamped once per host loss) while a race scene is live on
  this machine, the engine starts the standard quit-to-menu transition
  (`gGotoMode = MAIN_MENU_FROM_QUIT`). Latched per notice stamp so it fires once.
  A client that only sat in the lobby is already "on the menu" and is left alone.
- **UI side** ([`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp), DrawDisconnectNotice):
  points the Spaghetti menu at Enhancements -> Multiplayer and opens it if closed.

## Debugging discipline (learned the hard way, 2026-12-12)

A "simple setting" (host CPU-opponent count not persisting across leave -> re-host)
took ~15 rounds because the fix was reasoned about instead of observed. The bug was
a single guard (`if (savedCpus > 0)`) that treated a legitimate `0` pick as "unset",
and the user's own log already contained the answer. Rules that would have saved it:

1. **Read the log before theorising.** The netplay instances write to
   `netplay/{host,client}/logs/Spaghetti Kart.log`. Before any "it doesn't work"
   round, open the log from the user's last run and grep for the relevant state.
   Ground truth beats reasoning about code paths every time.
2. **Instrument early, instrument cheaply.** When a state value is misbehaving, add
   a one-line `SPDLOG_WARN` at each point that reads or writes it (set, save, load,
   apply) and ask for ONE reproduction. The log then shows the exact value at each
   step and names the broken transition. Do not ship a speculative fix and ask the
   user to test it repeatedly.
3. **0 is a value, not "unset".** Any persisted integer that is legal at 0 (CPU
   count, item counts, thresholds) must not use `> 0` / truthiness as an "is it set"
   test. Use a sentinel (e.g. `-1` = never saved) or an explicit presence flag. This
   is the exact class of bug that bit here.
4. **Check the binary the user actually ran.** `netplay/common.bat` robocopies the
   built exe into each instance folder. Compare the exe timestamp against the log
   timestamp before concluding "the fix didn't work" — the user may be on a stale
   build, or (as here) on the fixed build with a different latent bug.
5. **One hypothesis per round, verified.** If a fix is guessed, say so and gate it on
   evidence; never stack unverified fixes, because a wrong one masks the real bug and
   burns the user's patience.

## Build + verify (project-wide — do NOT rediscover the toolchain)

Run **`build_check.bat`** from the repo root after any netplay change; success
line is `BUILD+SELFCHECK OK` (verified working 2026-11-26). It chains the two
gates:

1. **Game** — `"%ProgramFiles%\CMake\bin\cmake.exe" --build build\x64
   --config Release --target Spaghettify`. The cache in `build\x64` is already
   configured with generator `"Visual Studio 18 2026" -A x64`; if it is ever
   missing, reconfigure once with
   `"%ProgramFiles%\CMake\bin\cmake.exe" -S . -B build\x64 -G "Visual Studio 18 2026" -A x64`
   (this is what `cmake.bat` does minus the self-check).
2. **Wire protocol self-check** — `tests/net_selfcheck.cpp` is standalone
   (no game headers) but needs `cl.exe`, so enter the MSVC env first. On this
   box `vcvars64.bat` lives at
   `C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat`
   — note the `18`, not `2022`, and `vswhere.exe` prints nothing here (don't
   trust it; the batch file probes both Program Files trees instead). Manual
   equivalent: `call <vcvars64.bat> && cl /nologo /EHsc /std:c++17
   /Fe:%TEMP%\net_selfcheck.exe tests\net_selfcheck.cpp && %TEMP%\net_selfcheck.exe`.

Any protocol change (`NetProtocol.h`) MUST pass gate 2 before LAN testing, and
both machines must run the same `kProtocolVersion`. Expect 3 pre-existing
C4267 warnings in `NetPuppet.cpp` (`CM_FindActorIndex` → int32_t) — noise, not
regressions.

## Scope freeze (owner decision)

In scope: **lobby, racing together, name tags, working items, mid-race join
(takes over a CPU kart, owner decision 2026-11-26)** — that's it.
Explicitly out: drift-smoke sync (vanilla look is fine), GP campaign flow, battle
mode netplay, internet play, host migration, UDP discovery. (Mid-race rejoin was
moved back IN with the join feature: the join path itself is the rejoin path.)

## Status: what already works

| Area | State | Where |
|---|---|---|
| TCP transport, mailbox, IO thread | done | `src/engine/network/TcpTransport.*` |
| Hello/Welcome/Lobby/Ready/Select/Start wire protocol + modset-hash guard | done | `NetProtocol.h` (now v9, see item-replication.md) |
| ImGui multiplayer window: host / join by IP / roster / ready / character pick / track pick | done | `src/port/ui/MultiplayerWindow.cpp` |
| Race start sync: track hash + shared seed, both machines switch to RACING | done | `NetPuppet::OnRaceStart` |
| Grid mapping: slot ↔ playerId bijection, same kart on same tile everywhere, character per roster slot | done | `NetPuppet` + `NetplayRowForGridIndex` in `spawn_players.c` |
| Puppet karts: CPU/human control stripped, snapshot lerp + snap, lap count | done | `NetPuppet::UpdatePuppets` |
| Host-only AI filler for empty slots broadcast to guests | done | `SetFillerProvider` |
| Pause ownership: host pauses, guests follow (guest START ignored) | done | `SyncPause` + guards in `race_logic.c` / `menu_items.c` |
| Minimap shows full field in net races | done | `func_8004F3E4` in `render_objects.c` |
| Name tags over remote karts (`AText` FOLLOW_PLAYER, respawn-safe after scene wipe, hidden for self) | done | `NetPuppet` + `engine/actors/Text.*` |
| Solo-test ghost to exercise the puppet path on one machine | done | `IsSoloTest` / `SetGhostProvider` |
| Item replication: held replicas, throws, hits, thunder, star/boo/window mirrors | code done, LAN test pending | `NetPuppet.cpp` + item events (v8) |
| CC speed (host-authoritative): host picks the CC value every machine races at; default 150 = vanilla | code done, LAN test pending | `NetProtocol.h` (v23), `NetSession`, `NetPuppet::NetCcSpeedOverride`, `MultiplayerWindow` |

## Roadmap: P-phases + Milestone I

**P0 — transport & lobby** ✅ (complete)
- TCP transport, mailbox, IO thread (`src/engine/network/TcpTransport.*`)
- Hello/Welcome/Lobby/Ready/Select/Start wire protocol + modset-hash guard (`NetProtocol.h`)
- ImGui multiplayer window: host / join by IP / roster / ready / character pick / track pick (`src/port/ui/MultiplayerWindow.cpp`)

**P1 — race presence** ✅ (complete)
- Race start sync: track hash + shared seed, both machines switch to RACING (`NetPuppet::OnRaceStart`)
- Grid mapping: slot ↔ playerId bijection, same kart on same tile everywhere, character per roster slot (`spawn_players.c`)
- Puppet karts: CPU/human control stripped, snapshot lerp + snap, lap count (`NetPuppet::UpdatePuppets`)
- Host-only AI filler for empty slots broadcast to guests (`SetFillerProvider`)

**P2 — race UX** ✅ (complete; drift-smoke sync dropped by owner decision, vanilla look accepted)
- Pause ownership: host pauses, guests follow (`SyncPause` + guards in `race_logic.c` / `menu_items.c`)
- Minimap shows full field in net races (`func_8004F3E4` in `render_objects.c`)
- Name tags over remote karts, respawn-safe after scene wipe (`NetPuppet` + `engine/actors/Text.*`)
- Solo-test ghost to exercise the puppet path on one machine (`IsSoloTest`)

**P3 — race results flow** ⏸ not started (deferred by the scope freeze; needs an owner go-ahead to schedule). Dead wire today: `PacketType::Result` + `ResultPayload { standings[kMaxPlayers] }` serialize fine but have zero game-side callers (`NetSession.cpp` case is `break; // P3`). Remaining work:
- Host: on race end, map slot → placement and broadcast `Result`; everyone exits the race together (exit sync rides this packet).
- Guests: show final standings (puppet slots ranked by mirrored lap data, not vanilla CPU ranks); suppress the local-only screen divergence.
- Return-to-lobby handoff so the next race starts from the same lobby without restarting the session.

**P4 — disconnect & exit handling** ✅ code-complete (2026-12-05; LAN test pending).
- **P4b ✅ code-complete: lost client's puppet becomes an engine AI filler.** `NetPuppet::UpdatePuppets` arms on a puppeted slot's used→unused flip (the session's `PeerDisconnected` clears the slot the frame the socket dies), drops the departed driver's name tag, and `kAdoptDelayFrames` (8) later calls `HandLostKartToAI`: drops the mirrored held item (ClearLocalItem + Stow broadcast, exactly the mid-race-handoff seam), clears `BOO_EFFECT`/alpha, raises `PLAYER_CPU`, clears `PLAYER_HUMAN`, clears the `sPuppetMask` bit and puppet bookkeeping. That is the exact inverse of the puppet claim (`UpdatePuppets` strips those same flags), and it's how vanilla spawns these karts. The existing filler seamer already serialises every `!used` slot's kart under the same slot tag, so guests keep puppeting the same playerId — invisible on their screens — and the driver can rejoin into his own kart (Takeover → host drives until the first State lands → puppet path re-strips `PLAYER_CPU`). Host-only; retries if the row has no spawned kart yet. LAN test pending.
- **Guest mid-race ✅:** host loss already `Leave()`s; the disconnect banner (notice surviving `Leave()`, `NetOverlay::DrawDisconnectNotice`) surfaced the "host lost" message the plan asked for.
- **P4a ✅ code-complete 2026-12-05 (protocol v22).** `PacketType::Bye` now carries a `ByePayload { reason }`: a client's `Leave()` sends it to the host BEFORE `mTransport.Disconnect()` closes the socket, and the host's `HandleBye` releases the slot exactly like the `PeerDisconnected` path (used→unused flip, `mRemote` wipe, lobby snapshot, spectator erase) with the reason logged (`[Net] Peer N said Bye: ...`). The used→unused flip is what arms the P4b AI hand-back, so a voluntary exit now hands the kart to an AI a frame earlier than TCP teardown detection would. The socket teardown that follows queues one more `PeerDisconnected` for the peer, which is harmless: `SlotOfPeer` no longer matches once the slot is cleared. Self-check: `TestBye` (wire round-trip, reserved id 10, truncated-payload guard, `kProtocolVersion >= 22`).
  - **Rig run 2026-12-05: the teardown path PASSED twice, the Bye path was NOT exercised.** Both exits went through `PeerDisconnected` (`Peer 1 disconnected` → `A player left` → `kart 1 handed back to the AI` 233 ms later, the P4b adoption working), with NO `said Bye` line — i.e. the client never sent one. The rejoin half passed (`Peer 2 connected / Spectator watching the race`). Two explanations were live and the logs could not separate them: the client ran an older exe, or the exit was a process kill rather than the Leave button. Both facts needed to decide are now logged at WARN (see the log-plumbing note above), so the next run answers it from the logs alone.
  - **Rig run 2026-12-06: the WARN lines settled it — the packet was queued and then DROPPED, and the fix is a flush.** Client log: `Spaghetti Kart 1.0.0-60-gce0f9358f` at startup, then `[Net] SendBye to host peer 0 reason='left the game'` at 18:26:20.302, `[Net] Offline` 3 ms later. Host log: `Peer 1 disconnected` at 18:26:20.334, `kart 1 handed back to the AI` at 18:26:20.567 — and NO `said Bye`. Same build on both (the version lines match), the client DID send, the host never received: `Leave()` queued the Bye and immediately called `mTransport.Disconnect()`, which joins the IO thread and closes the sockets — a packet still sitting in `sendBuf` at that instant never goes out. The comment that shipped with the feature assumed the IO thread would flush it first; it does not, and the log proved it.
    - **Fix:** new `TcpTransport::DisconnectFlushed(timeoutMs = 200)` — waits (bounded, yield-spin, WARN on timeout) until every peer's `sendBuf` is empty, then calls the existing `Disconnect()`. `NetSession::Leave()` now calls it after `SendBye`. Bounded so a dead link cannot hang the game thread; on timeout it closes anyway and logs, so the worst case is exactly today's behaviour. Both instances re-verified `BUILD+SELFCHECK OK`.
    - **Open, separate, and NOT caused by this feature:** after the rejoin the returning driver's kart kept the rank the AI had earned while it was away (owner: "was clearly First, then I rejoined and he stayed 2nd"). That is the v12 progress-rank rule working as designed — the AI's progress outranks the joiner's, and the joiner only climbs when it is physically overtaken. Whether a rejoiner should be re-seeded to its own progress is a design question, not a bug; left open deliberately.
  - **Rig run 2026-12-06 (second, after the flush fix): the Bye path is now VERIFIED end to end, and the "weird effects after a quick rejoin" are explained and benign.** Both instances on `1.0.0-60-gce0f9358f`, no exceptions in either log.
    - **Bye verified twice:** client `[Net] SendBye to host peer 0` at 18:31:23.129 → host `[Net] Peer 1 said Bye: left the game` at 18:31:23.158 (29 ms later, BEFORE `Peer 1 disconnected` at the same ms) → `kart 1 handed back to the AI` 233 ms later. The flush fix works: the packet that was previously dropped in `sendBuf` now reaches the host. Second exit identical (`Peer 2 said Bye` 18:31:41.796).
    - **The "weird effects" window, measured:** the owner rejoined ~7 s after the first Leave (Peer 2, spectator), then again ~11 s later (Peer 3) and took the kart over at 18:31:53.063. The host's `PuppetDbg` shows exactly what the eye saw: for ~0.5 s after the takeover the puppet's drawn position ping-pongs (`pw` alternates between the joiner's fresh grid pose `(-159,-44,-160)` and the taken-over kart's live pose `(-385,-140,-39)`, `rawerr` spiking to 256 then settling), because the joiner's scene is still loading its own kart while the host keeps broadcasting the CPU kart's pose for that row. It self-corrects within a dozen frames once the joiner's first State lands — the same handoff settle the v9 design already documents (`mMidRaceJoin`/`mSentRealState` sentinel). Not a new defect; the owner's "now it seems ok" matches the log exactly.
    - **Rank after the takeover** stayed `engine[1 0]` on both machines throughout — the two screens agreed the whole time, so the "stayed 2nd" observation above is a shared, correct standing, not a divergence.

**Probe run 4 — first CLEAN run (both machines `cull=0` and `reload=1`, 344 rows each, 01:15:03–01:16:00): no render dropout exists in the data.** Cross-tabulated by `tools/puppet_gates.ps1`: on **both** machines, **0 of 198 (host) / 0 of 180 (join)** samples in which the puppet projected inside the visible frame (`onframe=1`) had the engine's own draw bit clear — and 0 at every speed band (host: 0/120, 0/18, 0/14, 0/46). With culling behaving normally, the renderer accepted every puppet the camera could have shown. What the run does expose: the puppet is on-frame in only **198/344 = 58%** of samples on the host (180/344 = 52% on the joiner), and `draw=1 while onframe=0` occurs 42 times — the engine draws him, he just projects outside a `fov=40` vertical frame. That is framing, not culling. The only remaining measurable defect is placement: `posErr` mean 0 parked → **20 at spd ≥ 3.5** (max 25), only **46%** of it along the owner's heading (mostly perpendicular), ≈ **68 ms** of travel against a ~33 ms snapshot interval. **This run cannot prove `gNetForcePuppetModelRefresh` is load-bearing** — it was ON throughout, and a drawn-but-invisible kart (bad texture/model state) looks identical from the outside. The A/B still owed is the same race with that toggle OFF.
**Probe field removed — `queued=`, a measurement trap.** It read 0 on 198/198 on-screen samples, which looks exactly like "the renderer dropped every kart" and is false: `gPlayersToRenderCount` is reset to 0 at `render_player.c:349` and `:389`, so the load list exists ONLY inside the render pass and always reads 0 from the logic thread. `player->unk_002`'s draw bit is the authoritative render decision instead, because `try_rendering_player` renders a kart iff it is set. Related, and expected: the probe's `incone` disagrees with `draw` in 14+36 of 344 rows because the real gate uses radii `D_80165578 + sp30` / `D_8016557A + sp2C` with per-frame offsets from `func_8001F980` that the probe does not replicate, and `draw` is sampled one frame stale — trust `draw`, not `incone`.

**Root cause of the overtake dropout — the last-resort model-refresh branch never fires for puppets (2026-11-30).** The A/B that cracked it: single-player Mario gets overtaken by CPUs repeatedly and "looked perfectly", while the puppet was already provably within ~2 units of the owner's true position — so camera/FOV/cull AND interpolation are innocent, and the bug is puppet-specific inside the render path. [`init_render_player`](../src/render_player.c:211) queues a kart's model in three tiers: tight cone (:211, radii `D_80165570/72`), wider cone (:225, `D_80165574/76`), then a last resort at :244 that queues **only** when the animation frame jumped by more than `0x13` OR `D_80165190[screen][player] == 1`. A locally driven kart satisfies that for free — `player_controller.c:598-620` raises `CHANGING_ANIMATION` and its `animFrameSelector` swings as it accelerates/drifts/gets hit — but a puppet's animation state is only whatever the snapshot mirrors, so its frame selector can sit still for long stretches. A kart CLOSE enough to fail both cones (exactly an overtake alongside the driver) then never gets queued at all and draws as nothing. Fix = raise the engine's own reload request unconditionally for puppets: `D_80165190[0][pid] = 1` every frame in `UpdatePuppets`, behind CVar `gNetForcePuppetModelRefresh` (default ON, exposed in the Developer menu so it can be A/B'd on one build). NetPuppet already used this flag for the squish/recovery pops, so no new mechanism. **Caveat if it does not fix it:** `gNoCulling` was ON in runs 1 and 2 — it forces `check_player_camera_collision` true and pins `D_801651D0` at 0, stopping the kart-texture DMA double-buffer from alternating, so that setting alone can make a correctly-placed puppet invisible. Run 3 must have it OFF on both machines. Probe additions for that run: `pw=`/`prot=` (puppet absolute pos + heading), `tgt=` (dead-reckoned target), `ndc=`/`onframe=` (real projection test), cadence 30→10 ticks. `tools/puppet_diff.ps1` correlates the two logs; its own two bugs (case-insensitive loop variable clobbering the array; `camera1->rot[1]` stored negated vs `player->rotation[1]`) each produced a false conclusion before being found.

**Probe run 2 — netcode EXONERATED (host + joiner logs, 00:12:41–00:13:28, 94 rows each, stock Luigi Raceway, owner says "Luigi almost invisible at high speed on Mario's cam").** Correlated the two logs by wall clock with `tools/puppet_diff.ps1` (course coordinates are the shared reference, so the unsynchronised clocks don't matter; the two clocks were in fact within 8 ms). For each pair, "truth" = the remote driver's own absolute position (`me=` on HIS log) minus the local driver's absolute position, projected onto the LOCAL CAMERA's heading; that is compared against what the local machine actually rendered (`fwd`/`lat`). Result: **`latErr` mean 0, RMS 2 units, max 11; `distSeen - distTrue` mean −1.** The puppet is drawn where its owner really is — so interpolation lag, extrapolation overshoot and snapshot staleness are all ruled out as the cause (`age` max 34 ms, `err` max 61). Two measurement bugs had to be fixed before that number meant anything: (1) PowerShell variable names are case-insensitive, so `foreach ($h in $H)` clobbered the array being iterated and only 2 of 94 pairs paired; (2) `camera1->rot[1]` is stored NEGATED relative to `player->rotation[1]` (visible in the log: `myrot=3442 camrot=-3444`), so projecting truth with the player's yaw mirrors the lateral axis and fabricates ~70-unit errors. Also note `Player.speed` is PER-FRAME: `spd=5.8` is ~350 units/s (verified against `me=` displacement, 174 units per 500 ms), so run 1 was real driving, not parked. What is left: the visible frame is the binding constraint — `fov=40` at 4:3 is a ±20° vertical / ±26° horizontal half-angle, so a kart 50 units ahead and 40 to the side (38.6°) is outside the picture no matter how accurate the netcode is; the ±58° cull cone is strictly wider than that, so the cone can never be the limiter. `gNoCulling` was AGAIN on for this run (every row `cull=1`), which (a) makes the sampled `draw` bit meaningless and (b) leaves the kart-texture path in its abnormal pinned-`D_801651D0` mode — so a dropout in these logs may even be self-inflicted by that setting. Probe extended to settle it without another guess: `pw=`/`prot=` (puppet absolute position + heading), `tgt=` (dead-reckoned target), `ndc=`/`onframe=` (real projection test via `guPerspectiveF`'s vertical-FOV + `gScreenAspect` math) — `onframe=0` means "correctly off picture, camera never showed him" while `onframe=1` with a report of invisibility means the renderer dropped a kart that WAS on screen (model/texture/depth/alpha). Cadence tightened from 30 to 10 ticks (~166 ms) so a ~350 units/s pass can't slip between samples. **Run 3: `gNoCulling` OFF on both machines.**


**Probe run 1** (host log `C:\temp\sk-host\logs\Spaghetti Kart.log`, 23:55:11–23:56:12, 121 samples, slot1/pid1, Luigi Raceway) — inconclusive for the reported bug, but two hypotheses retired and one strongly promoted. Inconclusive because (a) every line has `cull=1`, i.e. `gNoCulling` was still ticked, and that cvar short-circuits `check_player_camera_collision` to true, so the sampled `draw` bit is forced — proven by a sample at `ang=-177.8` (dead astern) reporting `draw=1`; and (b) it was a parked-kart test, not the reported high-speed overtake (`spd` max 4.0; the `NetDiag` line beside it shows `p0 speed=0.0 lap=0`, puppets at 0.1). **Retired: transport stall** (`age` max 66 ms — healthy 30 Hz) and **height drift** (`y` bounded to −25..0 on a flat course). Also **the interpolation follow step is not chasing anything**: `err` max 25 units, so any positional error lives in the dead-reckoned target, not in the smoothing. What the run does show: at the distances an overtake actually happens (`dist` 8..183) **40 of 121 samples sit at `|ang| > 58`** — outside the ±58° cone. At `dist = 50` that cone's lateral half-window is only `50·tan58° ≈ 80` units, narrower than a kart, so a driver level with you is geometrically outside it and, with culling enabled, is not drawn. That makes the camera cone the leading cause and matches the complaint word for word ("overtakes me from the right or left"). Probe hardened for run 2: it recomputes the gate itself (`incone=` from `|rel| <= 0x293C` and `dist <= D_80165578`) and prints `rad=` (the live radius), so it stays valid regardless of `gNoCulling`. `D_80165578` is declared `extern "C"` locally because `spawn_players.h` wraps `NetplayRowForGridIndex`/`NetplaySkipGridIndex` in `extern "C"`, contradicting their C++ definitions further down this file (C2732). **Run 2 must be: `gNoCulling` off, actually racing at speed, reproducing a dropout.**

**Log plumbing any new netplay diagnostic must respect** (found 2026-11-29; cost one wasted LAN test run). `Context::InitLogging` is called with its defaults, whose release-build runtime level is **warn** (`Context.cpp:196-203`), so `SPDLOG_INFO` never reaches disk in the Release exe `build_check.bat` produces — netplay probes must log at `SPDLOG_WARN`. On Windows Release there is also **no stdout sink at all** (`Context.cpp:180-183` gates it on `(!defined(_WIN32)) || defined(_DEBUG)`), so the log *file* is the only output; the app directory resolves to `.` on Windows (`Context.cpp:605`), making the path `logs\Spaghetti Kart.log` next to the launched exe — and `ResetLogFile` (`Context.cpp:191`) deletes the previous run's log at startup, so copy it before relaunching.

**The same rule bit the Bye test, and it cost a second run (2026-12-05).** The P4a feature was verified on the rig as "no `said Bye` line in the host log", which could not be told apart from "the client was running an older exe" — because the two facts that would settle it were both logged at INFO and therefore invisible: the startup build string (`SPAGHETTI_VERSION`, `Engine.cpp`) and the Bye send/receive pair. All three are now `SPDLOG_WARN`: the version line in `Engine.cpp` (so every log starts with the exact build that ran), `NetSession::SendBye` on the client, and `NetSession::HandleBye` on the host. A "Leave did nothing" report is now diagnosable from the two logs alone: version lines first, then whether the send line exists, then whether the receive line exists. Rule restated for anything new: **a line you intend to read after a rig run must be WARN**, because the log file is the only sink and its level is warn.

**Open: puppet drops out of view during an overtake (owner LAN, stock Luigi Raceway, 2026-11-29).** Owner: as host, a client overtaking from either side is often not visible, worse at speed. `gNoCulling` was tried on host then client: "looked fine on track 1, same problem on track 2, ticking it on the client didn't help" — inconclusive, because that cvar is a blunt instrument that also overrides `guPerspectiveF`'s far plane, bypasses ~30 actor culls, and forces EVERY kart through the `render_player.c:211` load branch every frame (which pins `D_801651D0 = 0`, i.e. stops the kart-texture DMA double-buffer from alternating) — so the test can itself perturb the kart texture/DMA path. Course is stock vanilla on both machines, which rules out the modset-hash/asset-mismatch hypothesis (that hash is still the `LocalModsetHash` stub and would otherwise have been the prime suspect). Draw gate for other karts is a cone with apex at `camera1`, half-angle `0x293C` = 58 deg, radii from `func_80039AE4` (`SCREEN_MODE_1P` race: draw gate `0x4B0` = 1200, model-load 350/500) — all three tests are `check_player_camera_collision`, and the radii vary with screen mode and `gGamestate == ENDING`, never per track. Remaining hypotheses: (1) residual extrapolation lag leaves the puppet behind the camera cone at the moment of the pass — inherent to 20→30 Hz snapshots + one-packet-delta lead, mitigable not removable; (2) height — a puppet never runs collision so its `y` comes only off the wire (quantized fix16) plus the lead vector, and a drifted `y` draws the kart inside the terrain, which reads as "gone" and is cull-independent (and is plausibly track-dependent, matching "track 2"). Diagnostic added: `gNetPuppetDebug` (Developer > "Netplay Puppet Debug") logs per puppet every 250 ms `dist`, `ang` (deg off `camera1->rot[1]`), `y` (height vs camera), `err` (remaining interpolation distance to the dead-reckoned target), `age` (ms since last State), `draw` (`player->unk_002` bit 1 as latched by `func_8001F9E4`), `spd`, and the current `gNoCulling`. Waiting on a logged pass.

**Netplay — puppet position lag ("I'm ahead on my screen, behind on his"; owner LAN repro 2026-11-29).** Each machine simulates its OWN kart in real time and receives peers at the snapshot rate, so a peer is drawn one snapshot interval + one-way latency stale, and the follow step (`kFollowAlpha = 0.25` per rendered frame) adds several more frames of smoothing on top — at racing speed enough to invert a close lead on the receiving screen. Mitigated with **dead reckoning** in `UpdatePuppets`: the follow target is led by one interval of the peer's own movement, measured as the delta between two consecutive packets (`mPrevTargetPos`, so there is no speed/heading convention to get wrong and mirror mode can't bite it), capped at `kMaxLead = 400` units so a respawn/takeover teleport is never extrapolated. Overshoot when someone turns is corrected by the next packet — the normal look of the technique. Residual lag is one-way latency and is irreducible without lockstep. The RANKS are host-stamped (v12), so only the picture ever lagged, never the standings.
- Snapshot cadence also raised **50 ms → 33 ms (20 Hz → 30 Hz)** in `kStateIntervalMs`. Cheap by construction: `StatePayload` is ~36 B, so ~1 KB/s per peer and the host's relay of a full 8-kart field stays under 10 KB/s. `TCP_NODELAY` is already set on every socket, and nothing else keys off the cadence (no staleness/timeout threshold does; the lobby heartbeat and GP intermission are independent), so the dead-reckoning lead simply shortens along with it. The solo-test ghost's orbit phase step was rescaled to stay rate-independent. Tunables: `kLeadFactor` (0 = pre-fix behaviour), `kFollowAlpha`, `kStateIntervalMs`.

**Netplay fix — close-follow ghosting + one-sided bump (owner LAN repro 2026-11-29).** Symptom: with a remote kart sitting just behind another, the follower "can't be seen" (vanishes/jitters) on the leader's screen, and a bump animates on one screen but not the other; reproduced in both directions. Root cause: the vanilla kart-vs-kart contact resolver `func_802909F0 → func_802903D8` (`race_logic.c`, run every frame from `main.c process_game_tick`) wrote to **both** karts unconditionally — every machine applied the two-body impulse to its own kart AND to the remote one, including the `temp_f0_2 < 0.2` branch that hard-REPOSITIONS both to separate them, plus `effects |= 0x8000` on both. Each machine holds the other's kart only as a delayed, lerped snapshot, so the two machines' overlap tests disagree, which gives: (a) a puppet shoved off its network pose → through the rear-camera render-cull wedge (1-P race cull distance is only 350 units) → the "invisible kart", then yanked back by the next snapshot; (b) the `0x8000` bump never crossing the wire, so the animation showed only on whichever machine first saw an overlap.
- **Wrong first attempt (reverted same day — owner caught it):** guarding a puppeted row OUT of the loop (`!NetIsPuppetPlayer(i)` on both indices, mirroring the item-damage guard) removed the desync but also removed contact: "collision now is fully gone, they just drive through each other". Item collisions can skip puppets because the OWNER machine re-runs them; nobody else ever resolves a kart-vs-kart pair, so skipping the pair skips it for everyone.
- **Fix (per-side ownership gate inside `func_802903D8`):** `oneLocal/twoLocal = !NetIsPuppetPlayer(player - gPlayers)`; return only if this machine drives NEITHER kart; otherwise DETECT the overlap exactly as vanilla (against the puppet's rendered pose — the pose the local player is actually steering into) but apply every write (`0x8000` bump, `HIT_BY_STAR_TRIGGER`, battle-bomb `func_8008FC1C`, the velocity impulse + push-apart, the hard-reposition branch) to the LOCAL half only. Each machine pushes its OWN kart clear, so separation is real and mutual, resolved one half per machine, and no machine ever fights a network pose. Offline both halves are local → bit-identical vanilla. Host-vs-filler and filler-vs-filler still resolve normally on the host (fillers are not puppets); a client sees those pairs as puppet-vs-puppet and correctly skips them because the host already resolved them. LAN test pending.

**Milestone I — working items** ✅ code-complete 2026-11-26 (protocol v8) — only the manual LAN test checklist remains. Event semantics, protocol history and bugfix rounds: `plans/item-replication.md`.

**P5 — mid-race join** ✅ code-complete 2026-11-26 (protocol v9) — LAN test pending. A client that connects while the race runs is admitted into a free grid row that currently holds a host AI filler kart, and takes that kart over:
- `StartPayload.startMask` freezes the race-start occupancy; the grid row table, the skip-table and the spare-character walk all derive from the mask, never the live roster, so a late-loading machine reproduces the field every other machine spawned.
- Host `AdmitMidRace`: first free slot with a live AI kart → `Welcome + Start + Handoff` to just that peer. `HandoffPayload` (new) carries character/lap/held item/position/yaw/speed/path indices.
- The host keeps broadcasting its AI kart for that row until the joiner's FIRST State packet lands (track load takes seconds); the joiner's state provider sends a `slot = kNoSlot` sentinel while its own kart is not spawned, so no phantom puppet teleports onto other screens.
- Joiner: `NetPuppet::ApplyPendingHandoff` takes the spot with a self-healing state machine (the pure one-shot was undone by the scene's own `setup_race` re-park — field logs showed the kart parked back at the start line, flag E010, through the countdown). Rule: on each RISING EDGE of the engine's gate (`PLAYER_START_SEQUENCE|PLAYER_STAGING` set by scene spawn / pre-green re-parks) it teleports the kart onto the freshest host pose of the CPU kart (the host keeps broadcasting that kart tagged with the joiner's slot until the joiner sends real state; guest stores it via `mMidRaceJoin`/`mSentRealState` in `HandleState`), hands over its speed/lap/path bookkeeping, and thereafter clears the gate bits EVERY pre-green frame — between re-arms the joiner drives with full input while his own lights still flip. Release only after THIS scene ran pre-green and passed its green light (`mHandoffSawPreRace` guards the stale-scene case where `gRaceState==3` from a previous race), then one-shot item grant. `oldPos = pos` so teleports don't integrate as velocity. The sentinel (`slot=kNoSlot`) suppresses broadcasting our transient grid position until the spot is taken, so peers never see a start-line puppet and the host keeps feeding the live CPU pose. The host clears the kart's item window + held actor at handoff (`ClearLocalItem` + Stow broadcast); the joiner's grant (`func_8007ABFC`) re-creates it and the Equip watcher replicates it everywhere.
- The joiner's own grid row is never skipped by `NetplaySkipGridIndex` (row == localSlot bypass) — that row is exactly the one being taken over.

**P6 — deferred mid-race takeover (spectate, then pick a kart)** ✅ code-complete 2026-11-27 (protocol v10) — LAN test pending. Changes *when* the P5 commit happens, not the takeover machinery: a client that connects while the race runs no longer auto-grabs the first free kart. It joins as a **spectator** and chooses.
- Host `AdmitSpectator` (replaces the auto-`AdmitMidRace` on Hello during Racing): protocol/mod gate, then `Welcome{spectating=1, slot=kNoSlot}` and register the peer in `mSpectatorNames`. No slot → no scene build, no puppet, no phantom. Protocol v10 adds `WelcomePayload.spectating`, `LobbySlot.takeable`, `PacketType::Takeover{slot}` and `TakeoverPayload`.
- The host heartbeats the roster during Racing **only while spectators are present** (drivers aren't spammed), stamping each free row's `takeable` from a PURE probe (`NetPuppet::SetTakeableProbe` — reads the field's `gPlayers[pid]` existence/character, no item-strip/side-effects, unlike the handoff provider). `TakeableFlags()` is the single source: host = probe over its own karts (so a `Takeover` request is validated against the kart, never a spectator's stale view); client = the takeable bits that rode in the last Lobby snapshot.
- Client: `mSpectating` keeps it OUT of Racing state (client `mState` stays `Lobby` until it commits — the session never re-enters Lobby after Start, so the scene cannot build while spectating). The UI shows a take-over list (`net.IsSpectator()` branch) of `Take over <Character>` buttons over free+takeable rows; `RequestTakeover(slot)` sends `Takeover` and optimistically clears the local flag.
- Host `HandleTakeover`: re-validates `IsRowTakeover` + registered spectator, snapshots via the P5 handoff provider (item-strip happens here, once, at commit), then replays **`Welcome(slot)` → `Start(startMask)` → `Handoff`** exactly like v9 — everything downstream (`HandleStart`/`mAwaitHandoff`/`ApplyPendingHandoff`) is unchanged. If the kart vanished mid-flight, it sends a fresh Lobby snapshot (list refreshes) instead.
- Spectator disconnect (or Leave) just drops the peer from `mSpectatorNames`; no slot cleanup needed.
- **Bugfix (owner LAN repro 2026-11-27)**: after a guest leaves and rejoins as a spectator, the take-over list read "1 Luigi + several Marios" and tripped an ImGui duplicate-ID assert. Single root cause: a FREE row's ROSTER `character` is meaningless during a race (stale last-driver value, or the untouched default `0` = Mario for never-joined rows) and the UI labelled buttons from it. Fix: (a) `SendLobbySnapshot` substitutes the actual AI kart's character (via the same pure takeable probe the host validates with) into `LobbySlot.character` for rows it marks `takeable` while Racing — one publication point, so host validation and every client's labels agree; (b) the buttons are wrapped in `PushID(row)`, so identical labels can never collide in the ID stack. Feeds unaffected: `NetFeed` only phrases a join on an unused→used flip, and a used row is probe-skipped.

**P7 — in-race HUD: rank list + join/leave banners** ✅ code-complete 2026-11-27 (no protocol change) — LAN test pending. Three overlays the owner asked for (human count, who's leading with name+character, join/leave notices); **zero new wire traffic** — everything it shows already exists on every machine.
- `NetFeed` (`src/engine/network/NetFeed.{h,cpp}`): diffs consecutive roster snapshots into sentences (`X has entered the game and is Y` / `X has left the game` / `X is now Y`), 4-line ring buffer, 8 s TTL with a fade over the last quarter. Seeded silently by `ResetShadow()` on host/join/leave so a fresh session never replays history. Diff is driven from `HandleLobby` (clients/spectators) and from `SendLobbySnapshot` (the host never receives its own broadcasts, so it diffs what it just published) — joins, v10 takeovers and `Select` all already trigger an event-driven snapshot, so the feed is free.
- `NetOverlayWindow` (`src/port/ui/NetOverlay.{h,cpp}`): a `Ship::GuiWindow` (cvar `gMultiplayer.Overlay`, default on) that overrides `Draw()` to paint two independently anchored regions from the viewport, registered in `ImguiUI::SetupGuiElements`. Paints ONLY while a net race is live on this machine (`SessionRacesHere`), so a spectator's no-scene state shows nothing bogus.
  - top-left: `Players N/8` header (used-slot count = human count; CPU fillers are grid rows, not slots) over the whole field sorted by `gPlayers[].currentRank`. Each row: a **rank badge 1..8** (filled rounded square, gold for the leader) then **character name** then the **human's player name**, or `CPU` for AI fillers. This machine's own row gets a highlight band.
  - top-center: the `NetFeed` banner stack on the foreground draw list.
- v1 of the panel was rejected by the owner (too small, black squares, unreadable names) and rebuilt. Root causes: (a) fixed pixel constants (28 px icon, 232 px panel) read as tiny — everything is now derived from `ImGui::GetFont()->FontSize` and `CalcTextSize`, so the HUD scales with the UI-scale setting and the window auto-fits its content; (b) the CI8→RGBA portrait decode used the wrong palette layout (I assumed alpha in bit 15; LUS decodes tluts as `RRRRRGGGGGBBBBB A` with **alpha in bit 0**), so every portrait uploaded fully transparent → black square on a dark panel. Portraits are dropped entirely for now in favour of the character NAME (owner-approved fallback), which also removes the placeholder squares for CPU rows. Revisit textures via `Fast::TextureCodec::TLUT` if an icon is wanted later.
- ~~Honest limitation: local `currentRank` everywhere~~ **falsified by owner LAN repro, fixed in v11.** The engine's rank sort keys on `gCourseCompletionPercentByRank = -gTimePlayerLastTouchedFinishLine[pid]` (`code_80005FD0.c`), i.e. finish-line-crossing *history* — a client that joined mid-race has none for the other karts, and worse, the local `update_player_rankings` path never meaningfully runs for karts that exist there only as puppets. Result: a fresh joiner's list showed ITSELF 1st while the host (the only complete field) said 4th. v11 protocol: `StatePayload.rank` byte, stamped AUTHORITATIVELY by the host at its single emit seam (`ApplyRankStamp`: own kart, fillers, and while relaying a guest packet — overwriting the sender's claim), sourced from a `SetRankProvider` lambda reading the host's own `gPlayers[pid].currentRank`. Clients record `mStampedRank[slot]` from every State packet they receive (including the echo of their own — how a client learns its own rank) and the HUD sorts by the stamp, falling back to local `currentRank` until the first stamp lands (`kNoRank` init, reset at HostGame/Join/Solo/Leave).
- v11 part 2 (owner repro: the VANILLA 1st/2nd HUD badge still lied on the client after part 1): `NetPuppet::ApplyHostRanks` runs every tick after `thread5_iteration()` on CLIENTS ONLY and overwrites the engine's rank mirrors — `gPlayers[pid].currentRank`, `gGPCurrentRaceRankByPlayerId`, `…Dup`, and `gPlayerPositionLUT[rank] = pid` — with the stamps. One seam, so the vanilla place badge (`render_objects.c func_8004E800` reads the array directly), blue-shell targeting (uses the LUT), the rank-based item roll and the overlay's list all agree with the host by the frame after a packet lands. The host never re-ranks itself. The overlay dropped its own stamp-lookup fallback once this seam existed.
- v11 part 3 (owner repro: "worse now… wrong about the new joined player"): the first version of `ApplyHostRanks` patched rows ONE AT A TIME as stamps landed, so until the whole field was stamped, the rank arrays + `gPlayerPositionLUT` held a MIX of host stamps and fictional local ranks — two karts could claim the same place. Fixed: the overwrite is now ALL-OR-NOTHING (skip the frame until every live row has a stamp; stamps land within ~100 ms). Added a TEMPORARY `NetPuppet::RankDiag` (both roles, every 2 s, `[RankDiag] role engine[..] stamped[..]`) so a still-wrong field can be pinned to a column from the two machines' logs; remove once the owner signs off.
- **v12 — the real fix, per owner's spec "rank belongs to the KART, whoever drives it"**. v11 still synced the ENGINE's `currentRank`, and that number is wrong on the HOST too: `update_race_position_data` sorts by `-gTimePlayerLastTouchedFinishLine` — a TIMESTAMP. A kart that fell behind (or whose driver went away mid-race) keeps an old, small timestamp → high sort key → ranked **FIRST**. Owner's words: "he is a round behind and LAST, not first". v12: `NetPuppet::ComputeProgressRanks` ranks by `gCourseCompletionPercentByPlayerId` (= laps + lap fraction, `update_player_completion`; the engine maintains it for every `PLAYER_EXISTS` kart the host knows, puppets included, and sets -1000 for dead ones). `NetPuppet::SyncRanks` runs every tick after the engine on BOTH roles: the host overwrites its own `currentRank`/rank arrays/`gPlayerPositionLUT` with the progress order (fixing its own badge and item rolls too), and stamps the same numbers into every State packet (the `SetRankProvider` lambda computes fresh, no frame-order dependence). Clients keep the v11 all-or-nothing stamp apply. A stalled/away kart's progress stops while the field moves past it → it sinks, permanently, no matter who later takes over that kart.
- v12 fix-on-fix (owner: the client STILL showed the rejoiner FIRST): the client's **all-or-nothing stamp gate** was the culprit — it waited for every live row to carry a host stamp, but a row the host never broadcasts a kart for (grid bookkeeping can differ right after a mid-race takeover) can never be stamped, so the gate stayed shut and the client kept its fictional self-first ordering indefinitely. Replaced with **key-normalisation**: both sides feed one shared `NormalizeRanks(keys, out)` (`NetProtocol.h`, unit-checked by `TestNormalizeRanks` in `net_selfcheck`) — the host keys by inverted progress, the client keys by the host's stamps with any unstamped kart sunk below all stamped ones. Output is always a clean permutation of `0..live-1` (never two karts in one place). `RankDiag` now also logs an `unstamped=0x..` bitmask per machine, so a row stuck without a stamp is visible in the log.
- `kCharacterNames` moved to `NetProtocol.h` as the single source for the lobby combo, the takeover buttons and the overlay.

- v12 fix-on-fix 2 (**settled by the LAN logs, 2026-11-27**): the logs proved the HOST was right all along — `host ... engine[ 2 3 0 1] stamped[ 2 3 0 1]`, and the guest's kart sat at rank 3 (last) exactly as it should. The client line at the rejoin frame read `engine[ 0] stamped[ 3]`: my `NormalizeRanks` renumbered **densely over the karts locally live on that machine**, and in the ~1 s after a rejoin only the client's own kart has spawned (the puppets for the other rows land a moment later), so "3rd of 4" collapsed to "1st of 1". Fix: clients no longer normalise at all; `PlaceAtHostRanks()` (`NetProtocol.h`) copies the host's rank **verbatim**, and a kart whose stamp has not arrived takes the highest unused rank (sinks, never leads). `TestPlaceAtHostRanks` pins the exact logged frame.
- v12 fix-on-fix 3 (**the actual reason "still 1st after rejoin" survived every fix**: FRAME ORDER). The logs showed the client's arrays CORRECT (`engine[3] stamped[3]`) while the screen still drew 1st — because the HUD badge does NOT read `gGPCurrentRaceRankByPlayerId` directly. It draws a shadow array `D_8018CF98`, filled from the rank arrays inside `func_8005C980` (live path: `main.c race_logic_loop → func_8005A070 → func_8005C728 → func_8005C980`; paused path: `func_80290B14 → func_80059C50`). All of that runs inside `thread5_iteration()`, i.e. BEFORE `NetPuppet::Tick()` at the end of `push_frame` — so the badge was baked from the engine's stale/fictional values every frame, and the net correction arrived after the copy, forever. The `RankDiag` line runs post-fix, which is why the log looked perfect while the screen lied. Fix: new `extern "C" NetSyncRanks()` hook (`NetPuppet.cpp`) called from the TOP of both badge feeders (`func_8005C980`, `func_80059C50`), no-op offline; `SyncRanks` moved out of `NetPuppet::Tick` entirely and now also fires `RankDiag` at its own seam so the log reflects what the frame actually renders.

### LAN test log locations (owner's two-machine rig)

Two separate installs, so each machine writes its own log — read BOTH when
debugging netplay, and the `[RankDiag]` lines (every 2 s while a net race runs)
are the ones that matter for the v11/v12 rank pipeline:

- host:  `C:\temp\sk-host\logs\Spaghetti Kart.log`
- join:  `C:\temp\sk-join\logs\Spaghetti Kart.log`

`libultraship`'s `Context::InitLogging` now deletes the previous run's log (and
its `.1`-style rotations) before opening the rotating sink, so a file only ever
contains one session. Size cap 10 MB × 10 rotations stays as the within-session
bound. (Before this, sessions piled up and rotation silently evicted the oldest
run — i.e. the one under investigation.)

**Then:** P3/P4 and backlog below — needs a scope decision; nothing else is scheduled.

## The items gap — what Milestone I fixed (pre-milestone reality, kept for context)

Item **pickups stay local** by design: the item boxes are scene actors, each
client rolls for its own kart. That part was never the problem — no other
client displays your held item, so there was nothing to sync.

What broke was everything the item **does to the world**:

- A shell/banana you fired was spawned in the local `gObjectList` and simulated
  only on your machine. Other players never saw it.
- Local entities could still collide with puppet karts (`PLAYER_EXISTS`), so on
  *your* screen a puppet spun out from your shell while its owner saw nothing —
  a phantom, unfair hit.
- Thunder/star/boost from a remote player never happened on your machine.

All three are addressed by the event layer below. The protocol grew from the
original `EventPayload` to v8 along the way (release velocity, Equip/Hit, Stow,
Boo + window byte, Consume) — full event semantics and bugfix rounds live in
`plans/item-replication.md`.

## Item sync design (host-relayed events, entities simulated locally)

Keep it event-level, not host-authoritative simulation. LAN RTT makes this feel
right, and it reuses the entity spawn code as-is.

```mermaid
sequenceDiagram
    participant A as Attacker client
    participant H as Host mailbox
    participant V as Victim client
    A->>A: local player uses item, entity spawned locally immediately
    A->>H: EVENT Use, slot, itemId, pos, yaw
    H->>V: relay
    V->>V: spawn same entity from payload params
    A->>A: own entity hits V puppet -> suppress local effect, send
    A->>H: EVENT Hit, targetSlot, itemId
    H->>V: relay
    V->>V: apply real spinout/tumble to own kart, snapshot carries it away
```

Rules:

1. **Use** (also covers banana drop): fired at the trigger point where the item's
   use routine spawns its entity. Payload carries itemId + world pos + yaw +
   user speed; every client runs the same spawn call locally. Attacker spawns
   with zero latency; others within an RTT.
2. **Hit**: an owned entity colliding with a **puppet** is suppressed locally and
   sent as `Hit` instead. The victim client applies the effect to its own real
   kart (spinout/tumble/star-loss via the existing `apply_triggers` / effects
   paths in `player_controller.c` / `effects.c`). Collisions with local player +
   CPUs stay fully local and untouched.
3. **Self-effects that touch everyone** (lightning): broadcast `Use`; every client
   applies the effect to all karts it drives (local human + its CPUs); the owner
   additionally applies it to itself. Slight double-apply on the owner is
   harmless (effect is a state set, not an increment).
4. **Star/invisibility visuals**: shipped — `StatePayload.flags` carries the
   effect bits (drift, tumble/squash states, lightning, squish tint, star),
   `flags2` bit0 carries boo, and a per-snapshot window byte mirrors the held
   item so peers see who is holding what.
5. **CPU karts** keep fighting each other and local puppets purely locally —
   their shells hitting *human* karts must route through `Hit` the same way
   (owner of the victim applies; the CPU's owner machine suppresses).

Battle-mode items (Bob-omb tagging, balloon rules) inherit the same events but
the battle gamestate itself is not net-synced — deferred with all battle work.

## Why it was the final milestone (landed 2026-11-26; rationale kept for context)

- Items are the only remaining feature that touches the *protocol* and the
  invariant the puppet layer depends on (inert remote karts). Everything left
  (results screen, GP flow) can be bolted on after without re-opening
  race logic. — held true: the protocol never had to re-open kart/grid rules.
- Today's state was actively wrong in a net race (phantom spins), so this was
  a bug fix as much as a feature.
- Transport, event payloads, and consume/broadcast plumbing already existed and
  were dead code until this landed — the marginal cost was game-side only.

## Milestone I — working items (landed; only the LAN test remains)

- [x] I1: `Use` events. Shipped differently than sketched: instead of patching
      each use routine, `NetPuppet::SyncItems` watches the actor list once per
      frame for held→free transitions — one emit point, not six; triple shells
      and banana bunches ride for free (no engine throw site patched).
- [x] I2: Consume `Use` — `ApplyRemoteItems` spawns a free replica or flips the
      held replica in place from payload params; echoes from this machine are
      filtered via `NetLocalDrivesPlayer`.
- [x] I3: Entity-vs-puppet hits suppressed by `!NetIsPuppetPlayer(i)` in the
      shared damage loop (`racing/actors.c`) and reported back as `Hit`
      (`ReportItemHit` in `destroy_destructable_actor`).
- [x] I4: `Hit` consumed on the owner machine (`ConsumeHeldItem` kills the real
      item + Stow-broadcast); the damage itself is vanilla-local there and the
      tumble/squash look rides the snapshot effect bits back to everyone.
- [x] I5: Lightning broadcast (`use_thunder_item` → `NetBroadcastThunder`),
      star pass-through, effect-bit/window/boo mirrors per rules 3/4.
- [ ] I6: Test — the assert-based wire self-check is green
      (`tests/net_selfcheck.cpp`, run by `build_check.bat`); the two-instance
      part is the LAN checklist below.

Grew beyond this sketch during LAN testing (same milestone): held-item replicas
(Equip/Stow), fake item box incl. proper ground seating via `func_802A1064`,
star shell-pop, lightning flash/shrink mirror, Boo steal (`BooSteal`), and
free-item kills propagating globally (`Consume`) — protocol now v8.

## LAN test checklist (pending — both instances via `sk-netplay.bat`, builds 2026-11-26, protocol v8 both sides)

- [ ] Bananas: A drops bananas/bunch; B drives over them on B's screen → B spins,
      banana vanishes on BOTH screens. Then A drives over the same spot on A's
      screen → vanishes there too, nobody double-spins on stale copies.
- [ ] Fake item box: same drill — B touches A's dropped box → B flips, box deflates
      on both screens; A touching it spins normally and never sees a phantom box.
- [ ] Star: A uses star → shimmer/star particles run on B's screen for the full
      duration; B's shells hit A's puppet and pop harmlessly (no somersault) while
      A spins nowhere; after the star ends, shell hits somersault again.
- [ ] Thunderbolt: A uses thunder → A's kart flashes/shrinks/drives slower; B's
      puppet flashes and shrinks in sync and returns to normal at the same time.
      Star-powered victim shrinks less/not at all (vanilla filter).
- [ ] Squish: red/blue shell on a puppet → victim kart visibly squashes at hit time
      on BOTH screens, then recovery-bounce tint while getting up.
- [ ] Shells (I6 re-run): green spinout + red/blue somersault visible on both
      screens with matching timing; star-immune puppet unaffected.
- [ ] Consume propagation (v8 regression): A drops a banana; B's CPU drives over
      it on B's screen → banana gone on A's screen too (and vice versa); same
      with a rolling green shell before its timer would have eaten it.
- [ ] Boo: A rolls Boo while B holds an item → B's window empties on both
      screens, A's window shows the stolen item, B's puppet fades translucent +
      item-intangible on A's screen for the duration. Host rolling Boo to steal
      from its own filler CPU works too.
- [ ] Fake box seating (regression for the ground-clip fix): peer-dropped box
      rests ON the floor, not sunk halfway into it, on both screens; hittable.
- [ ] CPU opponents slider: host sets e.g. 4 CPUs, guest joins → grid has
      2 humans + 4 CPUs; slider value persists across sessions (config saved).
- [ ] Spectator takeover (v10): start a race host+1 CPU; a third machine joins
      while they're racing → it becomes a SPECTATOR (the Multiplayer window shows
      the roster + a "Take over <Character>" button per free kart, NOT a scene
      build); the driver's race is untouched. Pressing a button commits: that
      machine now behaves exactly like the v9 joiner above (appears ALREADY
      DRIVING at the chosen kart's live spot+speed, wearing that character).
- [ ] Spectator list stays live: while spectators watch, claim one kart from a
      second joiner → the other's button disappears on the next heartbeat; a
      rejected join (no free kart) shows "Race full, client rejected"; a
      spectator that leaves before picking leaves no residue.
- [ ] Mid-race join (v9) regression: the takeover mechanics (drop-in driving, no
      countdown freeze, CPU stops on peers when first State lands, held item, no
      grid-row shift for a second joiner) still work after the commit moved from
      Hello to Takeover.
- [ ] Mid-race join while the host itself races alone (0 CPUs, all-but-host
      rows free): joiner gets the row the host's cpuCount had filled; if none
      is fillable, status shows "Race full, client rejected".
- [ ] Rejoin as spectator after a Leave (v10 bugfix): host=Mario + guest=Luigi,
      the guest leaves and rejoins mid-race → its take-over list names the REAL
      characters of the free AI karts (no row of "Mario"), every button distinct,
      no ImGui duplicate-ID assert; taking any listed kart drops it in cleanly.
- [ ] Rank agreement (v11): after a mid-race takeover, the CLIENT's rank list
      shows the same 1..8 ordering as the host's within ~1 s (Luigi mid-field,
      not 1st); ordering updates as karts overtake on BOTH screens; a pre-stamp
      instant after the green light may briefly show local order.
- [ ] Race HUD (P7): during a net race every machine shows top-left `Players N/8`
      plus the whole field ranked, each row = character portrait + driver name
      (AI fillers dimmed as "Char · CPU"); ordering tracks on-screen positions
      through overtakes; a spectator (no scene) sees no HUD at all.
- [ ] Join/leave banners (P7): a mid-race takeover prints "<Name> has entered the
      game and is <Char>" on ALL machines INCLUDING the host; a Leave prints
      "...has left the game"; lines expire after ~8 s with a fade-out; a lobby
      character switch prints "...is now <Char>"; the 250 ms heartbeat produces
      no repeated lines (covered by the net_selfcheck TestFeedDiff).
- [ ] Item boxes (regression, expected already fine): each player's boxes roll
      items placement-based; opponent's held item appears above their puppet.
      By design a box is per-machine: puppets never consume one (they're exempt
      from the collision loop, and there is no box event), so a box a player
      took stays visible on peers' screens and remote karts visibly pass
      through boxes. Nobody can steal anybody's box; nobody shares a box pool.
      (Known cosmetic asymmetry: host filler CPUs eat the host's boxes while
      guests see those boxes untouched.)
- [ ] Battle balloons (if battle mode reachable): popped balloons drop on both
      screens; verify puppet balloon counts track the owner.

## Close-pass framing: widen the view for a nearby rival (2026-11-30)

Motivated by probe run 4, which showed the renderer never drops a puppet that is
inside the picture (0 of 198 host / 0 of 180 join on-screen samples undrawn), but
that the puppet is **off-frame 42% of the time** on the host (48% on the joiner):
the stock chase camera's `fov=40` (vertical) covers only +/-26 deg horizontal at
4:3, and a rival pulling alongside sits well outside that. Measured with
`tools/puppet_fov_headroom.ps1`; the horizontal half-angle needed to include an
off-frame kart is a median **53 deg** on the host and **30 deg** on the joiner.
The two machines see very different things, which is itself informative: the host's
off-frame karts are mostly just ahead and to the side, the joiner's are often
**behind the camera** (52% have `fwd<=0`, unrecoverable by any FOV).

`gNetPuppetFovWiden` (Settings → Developer → Netplay, **off by default**) adds a
vertical-FOV boost so a close remote kart stays framed. Implementation notes worth
keeping:

- The boost is returned by `NetPuppetFovBoost(playerId)` (NetPuppet.cpp) and applied
  in `camera.c` by writing **`D_80164498[playerIndex]`** — the engine's own per-player
  FOV addend, the same slot boost/Thwomp/etc. drive. `func_80014EE4` already ramps
  the real `fieldOfView` toward `base + addend` at 1 deg/frame, so the view eases
  open and shut for free. Writing `camera1->fieldOfView` directly does NOT work:
  `func_80014EE4` overwrites it every render pass (it runs from
  `skybox_and_splitscreen.c:505`), so a logic-thread write is erased before
  `GameCamera::SetViewProjection` reads it.
- **Two closed-loop traps, both found by reading `func_80014EE4` rather than guessed
  at, and both would have shipped as silent misbehaviour:**
  1. *Measure the addend from the ramp's BASE (40), never from the current FOV.*
     Against the current value the fixed point is `addend = (need - base)/2`, so the
     view only ever half-opens and the rival settles permanently half-framed.
  2. *Make the addend depend only on the rival's geometry, never on whether it is
     currently framed.* A "boost only if off-frame" test collapses into
     `addend = (need-base)/2` too, and worse, it **oscillates**: opening the view
     makes the kart framed, which drops the addend to 0, which pulls the view back
     in, which un-frames it — pulsing at the ramp's period (~25 frames). There is
     deliberately no "is it framed" branch; `need < 40` simply clamps to 0.
- `func_80014EE4` picks its base from **`D_80164678[playerIndex]`**: mode 0 → 40,
  modes 1/2/3 → 60. Since `kFovBase = 40` is assumed, the boost bails out unless
  `D_80164678[0] == 0`. Netplay racing *is* mode 0 (observed: `fov=40` on all 688
  PuppetDbg samples in run 4), so this only excludes the podium/menu/cutscene
  cameras, which should never have been touched and would have been opened 20 deg
  too far.
- A 5 deg `kFovMargin` is added to the measured half-angle: framed at the kart's
  *centre* means it sits exactly on the frame edge and clips.
- The hook is skipped while an effect owns the addend (`D_80164A08 != 0`) and during
  the GP staging zoom (`D_80164A28 != 0`), so it never fights another camera
  feature. Only the 1P chase camera is touched.
- FOV is **vertical** while a kart's offset is horizontal; the conversion goes
  through `SK::Net::VerticalFovForHorizontalHalfAngle` /
  `HorizontalHalfAngleForVerticalFov` in NetProtocol.h, covered by
  `TestFovConversion` in tests/net_selfcheck.cpp. Swapping the aspect direction is
  silent and only wrong at some ratios, hence the test pins `fov=40 @ 4:3 → +/-26 deg`.
- Boost is capped at 25 deg (lifts horizontal half-angle from ~26 to ~40 at 4:3) and
  only considered for karts 20–400 units ahead; behind the camera can't be framed.
- Known ceiling, deliberate: a kart genuinely beside or behind the driver stays
  unframed because a chase camera cannot see its own driver's blind spot; that is the
  single biggest residual slice of "the other kart is gone", and no FOV value fixes
  it without a second camera.

## Backlog (not scheduled — needs a scope change to enter)

- Race results screen sync → promoted to roadmap **P3** above.
- GP multi-race sequence, battle arenas netplay.
- Drift smoke / item visual extras (owner declined; vanilla look accepted).
- Disconnect mid-race CPU refill, lobby re-entry polish → promoted to roadmap **P4** above.
