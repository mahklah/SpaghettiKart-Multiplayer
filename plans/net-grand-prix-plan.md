# Plan: Netplay Grand Prix — current status

## Goal

Run a host-authoritative sequence of up to eight ordered map entries with one ephemeral, character-keyed championship. Normal entries use Versus; mixed race/Battle behavior is recorded in [`net-mixed-grand-prix-plan.md`](net-mixed-grand-prix-plan.md:1). Do not reuse the vanilla cup/save Grand Prix flow.

## Decisions and architecture

- The host freezes the ordered list, points table, CPU count, and timers in [`GpStartPayload`](../src/engine/network/NetProtocol.h:732). [`StartPayload`](../src/engine/network/NetProtocol.h:493) carries the current entry index and mode; [`ResultPayload`](../src/engine/network/NetProtocol.h:678) carries the authoritative per-entry order and result data; [`GpOverPayload`](../src/engine/network/NetProtocol.h:773) carries the final totals.
- Points are keyed by character rather than player or lobby slot. The full grid, including CPU fillers, participates. The championship table is **9/6/3/1**, then zero.
- Normal race entries remain engine Versus races. Battle entries reuse the existing Battle mode and the same [`NetSession::GpAwardCharOrder()`](../src/engine/network/NetSession.cpp:1556) scoring path; see [`net-mixed-grand-prix-plan.md`](net-mixed-grand-prix-plan.md:1). Vanilla Grand Prix cups, save data, and `grandPrixPoints` are not changed.
- For normal races, the first finisher starts the closing countdown (default 120 seconds; host setting 30–300 seconds). The host records arrival times and, when the countdown expires, scores finishers by arrival order and remaining karts by progress. Battle entries use the separate Battle timer instead.
- Between entries, the existing hot-swap path arms the next track through [`NetSession::AdvanceGpRace()`](../src/engine/network/NetSession.cpp:1728) without requiring a lobby visit. Results time is configurable, and clients receive the remaining next-track time in the result payload.
- Late joiners receive GP state, participation, finishers, and an archived result through [`NetSession::SendGpSnapshot()`](../src/engine/network/NetSession.cpp:1483). Entry-index checks and `alreadyAwarded` prevent stale or duplicate point awards.
- The finale seeds the podium ceremony from the shared standings and also provides the final scoreboard/map recap.

## Key findings

- Current wire version is **35** through [`kProtocolVersion`](../src/engine/network/NetProtocol.h:50). The current GP defaults are [`kGpDefaultPoints`](../src/engine/network/NetProtocol.h:721), [`kGpDefaultCloseSeconds`](../src/engine/network/NetProtocol.h:727), and [`kBattleDefaultSeconds`](../src/engine/network/NetProtocol.h:730).
- [`NetSession::StartGrandPrix()`](../src/engine/network/NetSession.cpp:1396), [`NetSession::BeginGp()`](../src/engine/network/NetSession.cpp:1419), [`NetSession::HostFinishGpRace()`](../src/engine/network/NetSession.cpp:1605), and [`NetSession::HandleResult()`](../src/engine/network/NetSession.cpp:1704) own the sequence and scoring transitions.
- [`NetPuppet::ProvideRaceResult()`](../src/engine/network/NetPuppet.cpp:1597), [`NetPuppet::TickGrandPrix()`](../src/engine/network/NetPuppet.cpp:1684), and [`NetPuppet::FillPodiumCeremony()`](../src/engine/network/NetPuppet.cpp:1462) connect race results, closing/finish handling, and the finale.
- [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:673) contains the ordered Grand Prix list and timer controls. [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp:275) contains the finale/result presentation and per-race recap.

## Completed work

- [x] GP state and wire payloads, character-keyed scoring, closing timer, finish board, hot-swap sequence, overlay/finale, podium ceremony, late-join replay, per-race result statistics, and stale/duplicate result protection.
- [x] Focused scoring, ordering, serialization, and protocol coverage exists in [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp).
- [x] Historical implementation records report [`build_check.bat`](../build_check.bat) as `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

## Code, build, and runtime status

- **Code:** the behavior above is implemented in the current source.
- **Build:** the green results above are historical records, not a new test result. This documentation-only compaction did not run a build or self-check.
- **Runtime:** current same-build two-rig verification remains pending for normal and mixed Grand Prix, CPU fillers, closing-timer ordering, results/countdown and close controls, podium/finale, late join/takeover, and starting another GP or Versus afterward.
- Canonical follow-up complaints and their detailed statuses remain in [`bugfixes.md`](bugfixes.md:804) and [`bugfix-client-disconnect-results.md`](bugfix-client-disconnect-results.md:62); they are not re-narrated here.

## Open decisions and canonical follow-ups

- No architecture decision remains open in this plan. The current decisions above are implemented in source.
- Canonical follow-up requests remain subject to runtime verification: result details, per-track scoring and timing, close controls, and the Versus hit feed. Their original complaints and statuses are retained in [`bugfixes.md`](bugfixes.md:804) and [`bugfix-client-disconnect-results.md`](bugfix-client-disconnect-results.md:62).
- The current close action is the mapped **Start OR B**; verify mouse and controller behavior on both rigs.

## Next step

Run the pending same-build two-rig Grand Prix and mixed-list verification. No build or runtime verification was performed for this compaction. All changes remain uncommitted for owner review.
