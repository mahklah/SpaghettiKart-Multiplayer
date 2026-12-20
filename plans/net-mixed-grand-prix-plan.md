# Plan: Mixed multiplayer Grand Prix

## Goal

Simplify the host multiplayer menu into one ordered **Grand Prix** map list. The host can mix normal race tracks and Battle arenas in that list; each entry automatically uses the appropriate rules, and every entry contributes to the same overall championship score.

This is a new feature plan, not a bugfix. No implementation has been changed yet.

Done when:

- The host no longer has separate Mode or single-track controls in this menu.
- The ordered list is labeled **Grand Prix**, not **Super Grand Prix**.
- A list such as Mario Raceway followed by Block Fort runs a race and then a Battle.
- Battle places 1–4 award the same championship points as race places 1–4.
- Battle uses its own host-authoritative timer, defaulting to five minutes, instead of the race finish-line countdown.

## Owner requirements (2026-12-20)

1. Remove the host Mode option. A normal Versus race is equivalent to a Grand Prix entry with CPU opponents disabled; the existing CPU-opponent control remains available and can be set to zero.
1a. Remove the standalone Track control for now and focus this host flow on Grand Prix.
2. Battle is selected automatically when an entry is one of the four Battle maps: Block Fort, Skyscraper (the request’s “skyscrapper” spelling), Double Deck, or Big Donut.
3. Label the unified list **Grand Prix**, not **Super Grand Prix**.
4. Allow mixed Grand Prix lists containing normal races and Battle maps, including Mario Raceway and Block Fort in the same list.
5. Apply overall championship points to Battle as well as races. Places 1–4 use the existing Grand Prix points values; places below fourth receive none.
6. Battle does not use the finish-line timer. It has a separate timer with a default of 300 seconds.

## Decisions

- Use the existing ordered Grand Prix list as the single host-facing map-selection UI. Remove the Mode combo, standalone Track combo, and standalone Start race/Versus path from this simplified host menu. CPU opponents remain a separate setting.
- Derive each list entry’s mode from the existing Battle-map classification. Do not add a second mode setting and do not require the host to choose race versus Battle manually.
- Keep the existing host-authoritative Grand Prix sequence and championship totals. A Battle entry is another scored entry in that sequence, not a separate championship.
- Reuse the existing per-race Result and Grand Prix scoring path for Battle. Convert the host’s Battle finishing order from lobby slots to character ids before calling the existing scoring logic, and ensure each entry is scored exactly once on host and clients.
- Keep the race finish-line countdown exclusive to normal race entries. Give Battle a separate host-authoritative match timer, defaulting to 300 seconds, and replicate its remaining time to clients and late joiners.
- Proposed timeout behavior for review: when the Battle timer reaches zero, the host ends the Battle and ranks survivors by remaining balloons, then by elimination history; that order feeds the Grand Prix points. This tie-break was not explicitly specified in the request.
- Reuse the existing engine Battle mode selected through Start payloads. Do not introduce a new engine mode or a second championship system.

## Key findings

- [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:306) currently contains the host Mode combo and filtered Track combo. The Grand Prix list at [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:505) currently excludes Battle arenas and has separate Start Battle and Start race branches.
- [`NetSession::StartGrandPrix()`](src/engine/network/NetSession.cpp:1331) broadcasts the Grand Prix setup and then starts its first entry through the normal race path. [`NetSession::AdvanceGpRace()`](src/engine/network/NetSession.cpp:1570) also starts subsequent entries through that path, which currently hardcodes the normal race mode. Mixed lists therefore need the current entry’s mode selected when each Start is armed.
- [`kGpDefaultPoints`](src/engine/network/NetProtocol.h:768) is the existing championship table: 9, 6, 3, 1, then zero. [`NetSession::GpAwardCharOrder()`](src/engine/network/NetSession.cpp:1442) is the shared host/client scoring seam and should remain the single points-awarding path.
- [`BattleOverPayload`](src/engine/network/NetProtocol.h:826) currently carries the Battle winner and elimination order through a separate result path. [`BattleResultOrder()`](src/engine/network/NetProtocol.h:999) provides a slot-based ordering helper, but Battle scoring still needs the slot-to-character conversion and integration with the Grand Prix Result flow.
- [`NetSession::HostBeginGpClose()`](src/engine/network/NetSession.cpp:1495), the existing closing-timer state, and [`DrawFinishCountdown()`](src/port/ui/NetOverlay.cpp:1052) belong to normal race entries. Battle currently has no equivalent match countdown in the inspected flow.
- [`NetPuppet::TickBattle()`](src/engine/network/NetPuppet.cpp:1955) already records eliminations and asks the host to finish a Battle. It is the integration point for the Battle match timer and for ending a timed-out Battle.
- [`NetSession::SendGpSnapshot()`](src/engine/network/NetSession.cpp:1397) already replays Grand Prix state and the active race closing timer to late joiners. The Battle timer needs equivalent catch-up handling so a joiner does not see a reset or missing deadline.

## Tasks

- [x] 1. Simplify the host menu and label the unified list **Grand Prix** (files: [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp)). Removed Mode, Track, and standalone Start race controls; race and Battle maps can be mixed; CPU opponents remain configurable.
- [x] 2. Add per-entry mode selection and Battle timer state to the session/protocol (files: [`NetSession.h`](src/engine/network/NetSession.h), [`NetSession.cpp`](src/engine/network/NetSession.cpp), [`NetProtocol.h`](src/engine/network/NetProtocol.h)). Mode is derived from each map hash; the 300-second default and live Battle deadline are replicated, including late-join snapshots.
- [x] 3. Add pure Battle-to-Grand-Prix ordering/scoring coverage (files: [`NetProtocol.h`](src/engine/network/NetProtocol.h), [`net_selfcheck.cpp`](tests/net_selfcheck.cpp)). Cover map classification, timer/result serialization, GP entry identity, and timeout ordering.
- [x] 4. Connect Battle completion to the Grand Prix sequence (files: [`NetSession.cpp`](src/engine/network/NetSession.cpp), [`NetPuppet.cpp`](src/engine/network/NetPuppet.cpp), [`race_logic.c`](src/racing/race_logic.c)). Battle entries use the shared Result/intermission/advance flow; standalone Battle exit is suppressed during a GP.
- [x] 5. Update the in-race overlay and finale (files: [`NetOverlay.cpp`](src/port/ui/NetOverlay.cpp), [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp)). Added the Battle countdown, separate Battle timer control, championship display during Battle entries, and explicit host result ordering.
- [x] 6a. Run build and focused self-checks (files: [`net_selfcheck.cpp`](tests/net_selfcheck.cpp), [`build_check.bat`](build_check.bat)). [`build_check.bat`](build_check.bat) reports `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
- [ ] 6b. Perform the two-rig mixed-list test. Verify Mario Raceway and Block Fort in one list, CPU fillers, Battle timeout and points, finale, and a late joiner. This has not been run in this environment.

## Implementation status (2026-12-20)

- Implemented the unified Grand Prix host list, automatic race/Battle selection, independent Battle timer, shared GP scoring, and Battle HUD/results.
- Protocol v32 carries the configured Battle duration, remaining timer updates, GP entry index, and explicit final Battle order.
- Race-start CPU count is frozen for participant/character mapping so mid-race joins do not change result mapping.
- Late results are rejected when their GP entry index does not match the current entry.
- Timeout behavior implemented as approved: host ends at zero; survivors rank by remaining balloons, then elimination history, with lowest slot as the deterministic tie-break.
- [`build_check.bat`](build_check.bat) passes, including the new focused self-checks.

## Next step

Perform the two-rig manual verification in task 6b. No commit has been made; all changes remain uncommitted for owner review.

## Open questions / blockers

- Confirm that timer expiry should end the Battle, rather than merely display zero. The plan currently assumes it ends the match.
- Confirm the proposed timeout ordering for multiple survivors: remaining balloons first, then elimination history. No other timeout rule was specified.
