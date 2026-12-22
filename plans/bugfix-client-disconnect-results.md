# Bugfix: client disconnect, results duration, and netplay cleanup

Complaints are retained verbatim in their original report order and identifiers. **Build green / build passed** entries below are historical implementation records, not current runtime verification. No build or runtime check was run for this documentation-only compaction.

## Original complaints

### Bug 1 — client window close crashed the game
> "the game just crashed as the client left (clicked x, not leave). is that normal?"
- **Status:** fixed, build green, runtime verification pending.
- **Cause/fix:** [`CleanActors()`](../src/engine/GarbageCollector.cpp:13) erased modded actors and shifted numeric indices, leaving a stale actor index for the CPU item strategy. It now replaces deleted modded actors with inert placeholders instead of erasing them, preserving indices. Historical build/self-checks passed; two-instance runtime verification remains pending.
- **Remaining caveat:** [`add_actor_to_empty_slot()`](../src/racing/actors.c:1323) still appends instead of reusing inert slots. Index shifting is prevented, but slot reuse remains a separate lifecycle follow-up.

### Request 2 — results-screen duration slider
> "have a slider that shows how long the end of the match results are shown until next game"
- **Status:** implemented, build green, in-game verification pending.
- **Cause/fix:** the Grand Prix intermission was fixed at 10 seconds. [`NetSession::SetGpResultSeconds()`](../src/engine/network/NetSession.h:169) and the host slider now store a validated 1–60 second setting, defaulting to 10; the host-only advance path uses it, so no wire change is needed. Historical build/self-checks passed; timing and persistence verification remains pending.

### Request 3 — remove obsolete parameter and naming
> "the whole --classic param is obsolete now. remove all the classic in the name."
- **Status:** implemented, build green, runtime verification pending.
- **Cause/fix:** the compatibility no-op and related active terminology were removed. [`ApplyNetLaunchArgs()`](../src/port/Game.cpp:1090) no longer accepts the flag, and the active launch flow uses neutral host/client/pair names in [`host.bat`](../netplay/host.bat), [`client.bat`](../netplay/client.bat), and [`pair.bat`](../netplay/pair.bat). Historical build/self-checks passed; a two-instance launch test remains pending.

## Later reports

### Report 1 — track result disappeared automatically
> "the track result only showed for a short time and then disappeared without any button press or click."
- **Status:** fixed, build green, **in-game verified by owner**.
- **Cause/fix:** [`DrawBattleBoard()`](../src/port/ui/NetOverlay.cpp:655) hid the track result after a hardcoded 10 seconds. The timeout was removed so only explicit Close or the host advancing to the next race hides it. Historical build/self-checks passed. The old fix note saying verification remained pending is superseded by the report’s explicit owner-verified status; this is not a new verification claim from the documentation compaction.

### UI request — enlarge race-result rank numbers
> "all good, the race result is fine now. can you increase the size of the number? like 1-4 is way to small"
- **Status:** implemented, build green, visual verification pending.
- **Cause/fix:** [`DrawBattleBoard()`](../src/port/ui/NetOverlay.cpp:655) drew ranks at the base result font size. Rank numbers now use 1.5× the base size with adjusted alignment; visibility timing and other result text are unchanged. Historical build/self-checks passed; visual verification remains pending.

### Report 3 — alive time stayed 00:00 for every player
> "the alive time stays 00:00 for every player"
- **Status:** implemented, build green, runtime verification pending.
- **Cause/fix:** [`NetPuppet::TickBattle()`](../src/engine/network/NetPuppet.cpp:1856) collected alive times but never copied them into the result payload. [`NetPuppet::TickBattle()`](../src/engine/network/NetPuppet.cpp:1973) now copies each slot’s collected value before sending the result. Historical build/self-checks passed; in-game verification, including confirmation that the course timer advances during Battle, remains pending.

### Report 4 — next-track countdown and readable rank badges
> "at the end of the race, show a countdown of when the next track starts."
>
> "the ranks are still to small and barely visible, since they are only white, they need a nicer color with border. comeone, you know how mario kart rank numbers look like."
- **Status:** implemented, build green, visual/runtime verification pending; not marked fixed pending in-game verification.
- **Cause/fix:** the countdown was not drawn and ranks were plain white text. [`NetSession::HostFinishGpRace()`](../src/engine/network/NetSession.cpp:1597) now sends remaining next-track seconds in normal and replayed results, and [`DrawBattleBoard()`](../src/port/ui/NetOverlay.cpp:655) shows the countdown plus larger gold/silver/bronze outlined rank numbers. A result-payload round-trip assertion was added. Historical build/self-checks passed; visual/runtime verification remains pending.

### Report 5 — host character remained after leave and rehost
> "weird bug, if i choose bowser as host, leave game and then host a new game, it does not fully reset it seems. also i turn to mario but the ranking box on the side still thinks i'm bowser"
>
> "i did not select mario at all, i was bowser before and started a new grandprix and was automatically mario"
>
> "just did a retest:
> i'm host as bowser
> i leave the grandprix
> i host new game
> im now mario but in ranking box i'm still bowser"
- **Status:** **open**; automatic Mario reset differs from the ranking label.
- **Cause/fix history:** [`gCharacterSelections`](../src/menus.c:68) had four entries while netplay writes eight, causing out-of-bounds writes; it now uses the eight-player limit. [`CollectRows()`](../src/port/ui/NetOverlay.cpp:1282) now uses the roster character for occupied human rows, and [`func_8005C980()`](../src/code_80057C60.c:2259) refreshes the original ranking cache during netplay. These partial fixes built successfully but did not resolve the owner’s retest. Later Reports 6–7 record related host-restore and spawn-ready fixes; they do not change this report’s recorded open status.

### Report 6 — live balloon ranking and host character reset diagnostics
> "it is still the same, please add debug information to tackle that problem. i don't understand why mario is auto-selected after leaving and starting again as host, it should remember my last selection. also the live ranking with the ballons on the left should update my player at least."
- **Status:** fixed, build green, **owner retest passed**.
- **Cause/fix:** the live board cached character identity on first sighting, host restore skipped the saved character after a role-latch gap, and the original menu did not consistently persist changes. [`NetSession::HostGame()`](../src/engine/network/NetSession.cpp:72), [`DrawSessionWidgets()`](../src/port/ui/MultiplayerWindow.cpp:532), [`DrawBattleLiveBox()`](../src/port/ui/NetOverlay.cpp:904), and [`player_select_menu_act()`](../src/menus.c:1564) now restore/persist the saved character and use current roster identity for live rows. Opt-in diagnostics use the existing battle debug setting. Historical build/self-checks passed; the owner’s latest retest passed.

### Report 7 — ranking list kept stale identities after a new Grand Prix
> "after a grandprix, i started a new one, and i was bowser and another player was bowser in the ranking box to the left. i bumped into mario and then bowser in the box lost a balloon. why we still have these problems? can't we reset this list after hosting a new game?"
- **Status:** implemented; build green, in-game retest pending.
- **Owner clarification (verbatim):** "The custom netplay overlay: rows with character names, player names/CPU labels, and balloon counts."
- **Cause/fix:** [`clear_all_player_balloons()`](../src/code_80057C60.c:5884) did not reset balloon counts, and [`DrawBattleLiveBox()`](../src/port/ui/NetOverlay.cpp:904) could cache old participants after the race ID changed but before new karts spawned. The shared reset now clears balloon counts, and [`NetplayGridSpawnSeq()`](../src/spawn_players.h:12) provides a spawn-ready boundary before participant caching. Historical build/self-checks passed; Battle → new Grand Prix retest remains pending.

### Report 2 — client kart labeled CPU after elimination
> "when the client LUIGI died and turned into a bomb, he became a "CPU" in the leaderboard (although was still controlled by the client)"
- **Status:** **closed — not reproducible; no fix applied**.
- **Cause/fix:** cause remained unknown after source/history investigation. The owner stopped the investigation because the error was no longer reproducible; no source edit, build, or runtime verification was performed, and no further investigation is planned.

## Current verification and next step

- **Owner-verified / passed:** Report 1 is recorded as in-game verified by the owner; Report 6 is recorded as owner retest passed.
- **Closed:** Report 2 remains closed as not reproducible; no fix or further verification is required.
- **Pending:** Bug 1 runtime; Request 2 timing/persistence; Request 3 launch; Report 3 alive times; Report 4 countdown/rank styling; the enlarged-rank visual check; and Report 7 in-game retest. Report 5 remains open.
- Run the two-instance launch and remaining runtime checks after owner review. Historical build-green claims do not establish current runtime verification. All changes remain uncommitted.
