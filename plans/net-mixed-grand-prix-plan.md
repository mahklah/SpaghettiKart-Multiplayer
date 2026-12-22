# Plan: Mixed multiplayer Grand Prix — current status

## Goal

Use one ordered **Grand Prix** list for normal race tracks and the four Battle arenas. Each entry automatically uses its map's mode, and every entry contributes to the same character-keyed championship. A list containing Mario Raceway and Block Fort must run a race followed by a Battle; Battle places 1–4 use the existing 9/6/3/1 championship values.

## Decisions

- The host uses the unified Grand Prix list; the old separate Mode, standalone Track, and standalone Start race controls are superseded. CPU opponents remain a separate host setting.
- Battle mode is derived from the map hash. Do not add a second mode setting, engine mode, or championship system.
- Battle uses the existing per-race result and scoring path. The host converts the final slot order to characters before calling [`NetSession::GpAwardCharOrder()`](../src/engine/network/NetSession.cpp:1556).
- Normal races keep the finish-line closing timer. Battle entries use the independent host-authoritative match timer, default **300 seconds**, and replicate its remaining time to clients and late joiners.
- Current timeout implementation: the host ends the Battle at zero. [`BattleTimeoutOrder()`](../src/engine/network/NetProtocol.h:1022) orders survivors by remaining balloons with lowest slot as the tie-break, then eliminated karts in reverse elimination order. Owner confirmation and two-rig verification remain for the intended timeout ordering.
- The unified list is labeled **Grand Prix**, and Battle maps are tagged `[battle]` in the picker and selected list. The picker choices are alphabetically sorted; the selected sequence remains host-editable with Up/Down controls.
- Per-entry results include winner/portrait presentation and points, with a configurable results display time. Battle countdown is displayed only when 60 seconds or less remain. Result close uses the mapped **Start OR B** action.
- The hit feed is always enabled; legacy protocol fields remain only for wire compatibility.

## Key findings

- Current protocol version is **35** through [`kProtocolVersion`](../src/engine/network/NetProtocol.h:50); mixed-entry timer/result metadata and later result/countdown fields are in the current payloads.
- [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:673) contains the unified list, alphabetical picker, Battle tags, finish-line timer, Battle timer, results-time control, and Start Grand Prix action.
- [`NetSession::StartGrandPrix()`](../src/engine/network/NetSession.cpp:1396) broadcasts the frozen list and starts entry zero. [`NetSession::StartRace()`](../src/engine/network/NetSession.cpp:266) and [`NetSession::AdvanceGpRace()`](../src/engine/network/NetSession.cpp:1728) select the mode from each current map hash.
- [`NetSession::HostFinishBattle()`](../src/engine/network/NetSession.cpp:429) converts the host's Battle order to a GP result, archives Battle statistics, enters the shared intermission, and broadcasts the result. [`NetPuppet::TickBattle()`](../src/engine/network/NetPuppet.cpp:1887) handles timeout and result ordering.
- [`NetSession::SendGpSnapshot()`](../src/engine/network/NetSession.cpp:1483) and [`NetSession::SendBattleTimerSnapshot()`](../src/engine/network/NetSession.cpp:1528) replay late-join state. [`NetSession::HandleResult()`](../src/engine/network/NetSession.cpp:1704) rejects stale entries and duplicate awards.
- [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp:907) contains the Battle live board, per-entry result board, championship display, and Battle countdown presentation.

## Completed work

- [x] Unified host list and automatic race/Battle selection.
- [x] Battle timer, final-order, late-join, and shared GP scoring integration.
- [x] Focused map-classification, serialization, timeout-ordering, entry-identity, and scoring coverage in [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp).
- [x] Battle/race result presentation, per-race statistics, finale, and subsequent result/close/feed follow-ups.
- [x] Historical implementation records report [`build_check.bat`](../build_check.bat) as `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

## Code, build, and runtime status

- **Code:** the unified mixed-list implementation and follow-ups above are present in current source.
- **Build:** the green results above are historical records, not a new test result. This documentation-only compaction did not run a build or self-check.
- **Runtime:** the two-rig mixed-list test has **not** been run in this environment and remains pending. It must cover Mario Raceway plus Block Fort, CPU fillers, Battle timeout and points, per-entry results, finale, late joiner, and follow-up UI/feed behavior.
- Canonical follow-up complaints and their detailed statuses remain in [`bugfixes.md`](bugfixes.md:804) and [`bugfix-client-disconnect-results.md`](bugfix-client-disconnect-results.md:62).

## Open decisions and canonical follow-ups

- Timer expiry ends the Battle in current source. Confirm that the helper's survivor ordering (remaining balloons, then lowest slot) and reverse elimination order for eliminated karts match the intended timeout rule; the earlier plan's “elimination history” wording is not a substitute for runtime verification.
- Canonical request: "sort the map list alphabetically but put a [battle] tag to the battle maps". The picker is sorted and Battle tags are present, but the current selected-list code retains insertion/Up/Down order; the alphabetical selected-list request remains unresolved pending owner review.
- Runtime confirmation remains for result timing/readability, close controls, Battle tags/countdown, and Versus hit feed. Canonical complaints and statuses remain in [`bugfixes.md`](bugfixes.md:804) and [`bugfix-client-disconnect-results.md`](bugfix-client-disconnect-results.md:62).

## Next step

Perform the pending same-build two-rig mixed-list verification in task 6b. No build or runtime verification was performed for this compaction. No commit has been made; all changes remain uncommitted for owner review.
