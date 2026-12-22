# Plan: Netplay Battle Mode — current status

## Goal

Provide host-authoritative LAN Battle on Block Fort, Skyscraper, Double Deck, and Big Donut: three balloons per kart, replicated hits and ghost-bomb/ghost states, CPU fillers, an agreed result, and a frozen result/restart flow. Battle arenas can also be entries in the unified Grand Prix list; standalone Battle and mixed Grand Prix share the engine and protocol pieces without sharing match-end authority.

## Decisions and architecture

- The host alone declares the winner, elimination order, final order, and result statistics. Each kart's owner authors its balloon, alpha, effect, and ghost state; peers mirror that state and never declare a local winner.
- Reuse the engine Battle rules for Battle entries. Normal race entries remain Versus; Battle entries select Battle through the start payload. Do not add a second engine mode or championship system.
- The four arena hashes are classified as Battle maps. The net field uses eight grid rows with deterministic opposite-pair spawns derived from the frozen start mask. If two-rig geometry testing finds an unsafe diagonal, the recorded fallback is the vanilla four-player positions capped to four rows.
- Battle has its own host-authoritative match timer, defaulting to 300 seconds, separate from the race finish-line closing timer. The mixed-Grand-Prix plan records the current timeout ordering and verification status.
- Results use the adaptive portrait board with host-provided hits, time alive, and remaining balloons. The stock N64 ranking menu is not activated for netplay. A standalone Battle holds the ended scene frozen while the host opens the multiplayer menu and can start again.
- The hit feed and hits display are always enabled. Legacy hit-feed wire fields remain only for compatibility and are ignored. Battle diagnostics remain switchable and contain no personal names or IP addresses.

## Key findings

- [`NetProtocol.h`](../src/engine/network/NetProtocol.h:30) declares current protocol version 35 through [`kProtocolVersion`](../src/engine/network/NetProtocol.h:50). [`StatePayload`](../src/engine/network/NetProtocol.h:521), [`HandoffPayload`](../src/engine/network/NetProtocol.h:617), [`BattleOverPayload`](../src/engine/network/NetProtocol.h:784), and [`BattleTimerPayload`](../src/engine/network/NetProtocol.h:798) carry the current Battle state, takeover, result, and timer data.
- [`NetSession::StartRace()`](../src/engine/network/NetSession.cpp:266) and [`NetSession::ArmRaceHost()`](../src/engine/network/NetSession.cpp:276) derive or stamp the entry mode. [`NetSession::StartBattle()`](../src/engine/network/NetSession.cpp:361) remains the standalone host path and refuses an active Grand Prix; mixed Grand Prix entries are armed through the normal GP start path. [`NetSession::HostFinishBattle()`](../src/engine/network/NetSession.cpp:429) owns the result broadcast and GP result conversion.
- [`NetSession::SendGpSnapshot()`](../src/engine/network/NetSession.cpp:1483) and [`NetSession::SendBattleTimerSnapshot()`](../src/engine/network/NetSession.cpp:1528) replay GP and Battle timer state to late joiners and spectators.
- [`spawn_players_netplay_battle()`](../src/spawn_players.c:788) supplies the net arena layout. [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp:1308) owns the shared ghost transition and result-hold behavior; [`race_logic.c`](../src/racing/race_logic.c:917) contains the GP and Battle exit seams.
- [`DrawBattleBoard()`](../src/port/ui/NetOverlay.cpp:657) and [`DrawBattleLiveBox()`](../src/port/ui/NetOverlay.cpp:907) provide the result and live Battle boards. [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:673) contains the current Grand Prix and timer controls.

## Completed work

- [x] Protocol and session work: mode-aware starts and takeover replay, Battle snapshots, ghost relay, host result authority, Battle timer replication, and late-join state replay.
- [x] Engine and UI work: arena spawns, full-field balloon/ghost presentation, collision and transition handling, CPU-only finish handling, adaptive result cards, always-on hit feed, and frozen Battle result/restart flow.
- [x] Pure Battle ordering, serialization, timeout, and protocol helpers are present in [`NetProtocol.h`](../src/engine/network/NetProtocol.h:967), with focused coverage in [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp).

## Code, build, and runtime status

- **Code:** the features above are implemented in the current source; this is not a claim that every path has been runtime-confirmed.
- **Build:** historical implementation records report [`build_check.bat`](../build_check.bat) with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`, including Battle protocol checks. This documentation-only compaction did not run a build or self-check.
- **Runtime:** current same-build two-rig verification remains pending. Historical owner runs and old log excerpts do not establish verification of the current tree.

## Canonical unresolved requests

The investigation and fix narratives remain in the canonical [`bugfixes.md`](bugfixes.md:19) log. The original Battle-plan complaints are retained here without repeating those narratives:

1. "put the feed in top right and scale it better to the screen size." — Bug 1 is implemented and build-green, with runtime verification pending.
2. "bring back the balloon count, you are now only showing the hit count. the hit count should only be shown if the option is activated. also remove total hit counts and the total players alive count." — Bug 2 is implemented and build-green, with runtime verification pending. The later always-on hit-feed decision supersedes the old toggle expectation.
3. "the ghost bomb does not detonate another player, it simply disappears and the other player takes no damage." — Bug 3 is implemented and build-green, with runtime verification pending. Later canonical owner clarification requires mutual detonation and the bomb-to-ghost transition; verify the combined current behavior on both rigs.

Later canonical Battle requests for ghost reactions and visibility, CPU-only finish, result statistics/layout, frozen result hold, close controls, CPU winner naming, and minimap filtering remain governed by [`bugfixes.md`](bugfixes.md:414); they are not reopened or duplicated here.

## Open decisions

- Confirm all eight spawn positions on both rigs. Use the recorded four-row vanilla fallback only if an arena demonstrates unsafe geometry.
- Confirm the later canonical Battle behaviors during runtime verification; their individual statuses remain in the canonical bug log.

## Next step

Run the pending same-build two-rig Battle pass across all four arenas, including opposite spawns, balloon pops, ghost-bomb contact and transition, CPU fillers, winner/result presentation, frozen hold, host restart, takeover, and Versus/Grand Prix regression. No build or runtime verification was performed for this compaction. All changes remain uncommitted for owner review.
