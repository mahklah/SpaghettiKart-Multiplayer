# Plan: Remove client-server netplay

## Goal
Retire the client-server simulation model completely and make classic netplay the only multiplayer model. Done when the client-server launchers, mode switch, input wire path, race-start mode field, and client-server-specific engine branches are gone; the protocol is version 34; classic item, rank, battle, bump, race-end, and mid-race-join behavior remains intact; and the build and network self-checks pass.

## Decisions
- Classic is the shipping model because each machine runs its own kart locally, avoiding the client-server round-trip delay documented in [`plans/netcode-architecture.md`](plans/netcode-architecture.md:197).
- Remove the client-server input packet, its payload and edge accumulator, and the client-server field from the start packet in [`src/engine/network/NetProtocol.h`](src/engine/network/NetProtocol.h:266). Bump [`kProtocolVersion`](src/engine/network/NetProtocol.h:47) from 33 to 34 so older incompatible builds are rejected during the existing handshake.
- Remove the client-server launcher flag and the [`gNetClientServer`](src/engine/network/NetPuppet.cpp:645) mode write. Retain the classic launcher flag only as a compatibility no-op so the existing classic launchers continue to work; do not retain any client-server activation path.
- Delete [`netplay/client_cs.bat`](netplay/client_cs.bat), [`netplay/host_cs.bat`](netplay/host_cs.bat), and [`netplay/cs_pair.bat`](netplay/cs_pair.bat). Keep the remaining classic launcher filenames to avoid unnecessary workflow breakage.
- Preserve shared classic behavior: owner-based kart state, remote puppet interpolation, host-relayed items, rank stamps, kart-bump deduplication, AI filler snapshots, mid-race handoff, Grand Prix and Battle lifecycle, pacing, and existing switchable diagnostics.
- Treat the old client-server design documents as history. Add retirement notes rather than rewriting their historical findings, and update the active multiplayer documentation.
- Do not commit automatically; leave all changes for owner review.

## Follow-up audit (2026-12-21)
- The executable mode flag, input packet/provider, own-kart puppet branch, and client-server-only engine guards are absent from active source and tests.
- Remaining `Role::Host`/`Role::Client` branches are intentional classic networking: host-relayed state/items, rank stamps, AI filler snapshots, Battle/GP results, and mid-race handoff.
- Found stale experiment comments in `NetPuppet.cpp`, `NetSession.cpp`, `NetProtocol.h`, and `tests/net_selfcheck.cpp`, plus a redundant local-slot name-tag check after the local slot was already skipped. These are cleanup items, not evidence of a runnable client-server mode.
- Generated, ignored files under `netplay/host` and `netplay/client` contain old `gNetClientServer` keys and old `[NetInput]` logs. They are local artifacts, not tracked source; leave user logs/settings untouched.

## Pre-removal findings
- [`NetPuppet::UpdatePuppets()`](src/engine/network/NetPuppet.cpp:2829) contains separate client-server own-kart puppeting, own-follow, lap, and item-window branches. The classic path already skips the local slot and uses the remote puppet path for peers.
- [`NetSession::HandleState()`](src/engine/network/NetSession.cpp:1913) has client-server-only host drop and local-slot exceptions. The classic host relay and mid-race stand-in behavior must be retained when those exceptions are removed.
- [`NetSession::Tick()`](src/engine/network/NetSession.cpp:855) sends the client-server input stream and suppresses client state in that mode. Both are separate from the normal classic state stream.
- [`check_player_use_item()`](src/racing/actors_extended.c:991) was widened to eight controller slots for client-server host-driven guest karts. Classic has one locally driven human kart per machine, so the vanilla four-controller scan can be restored while retaining ghost-controller remapping.
- [`handle_a_press_for_all_players_during_race()`](src/player_controller.c:4424) contains a client-server-only dispatch loop for nonzero player IDs. The local player dispatch and the shared netplay Battle case must remain.
- [`tests/net_selfcheck.cpp`](tests/net_selfcheck.cpp:103) contains tests only for the client-server input packet, edge accumulator, and start-packet mode field. Those tests must be removed or replaced with coverage for the remaining version 34 start fields.

## Tasks
- [x] 1. Update the wire format and self-checks: removed the client-server input packet, payload, edge accumulator, start-packet field, and their serialization; bumped the protocol to 34; removed obsolete tests and retained round-trip coverage for the remaining start fields (files: [`src/engine/network/NetProtocol.h`](src/engine/network/NetProtocol.h), [`tests/net_selfcheck.cpp`](tests/net_selfcheck.cpp)). Standalone network self-check passes with `ALL NET SELF-CHECKS PASSED`.
- [x] 2. Remove client-server session state and transport handling, together with the dependent puppet references: deleted input provider/storage handlers, mode flags, client-server start stamps, input send/receive cases, and mode-specific state guards while preserving classic state relay, rank stamping, handoff, and session reset behavior (files: [`src/engine/network/NetSession.h`](src/engine/network/NetSession.h), [`src/engine/network/NetSession.cpp`](src/engine/network/NetSession.cpp), [`src/engine/network/NetPuppet.cpp`](src/engine/network/NetPuppet.cpp)). Full build gate passed.
- [x] 3. Remove client-server-only puppet helpers and registration: deleted the host-active check, local edge recorder, remote-pad application, host-guest and client-own-kart helpers, input provider registration/reset, and mode publication from [`src/engine/network/NetPuppet.cpp`](src/engine/network/NetPuppet.cpp). Full build gate passed.
- [x] 4. Reduce puppet updates to the classic path: removed own-kart puppet and own-follow branches, client-server filler broadcasts, own-slot lap/item-window exceptions, and client-server item-steal handling; simplified the bump gate without changing bump events or remote interpolation (file: [`src/engine/network/NetPuppet.cpp`](src/engine/network/NetPuppet.cpp)). Full build gate passed.
- [x] 5. Remove engine hooks and restore classic human-kart conditions: removed the controller hook calls and declarations, simplified race-finish and hot-seat human checks, and retained local offline and classic behavior (files: [`src/main.c`](src/main.c), [`src/racing/race_logic.h`](src/racing/race_logic.h), [`src/racing/race_logic.c`](src/racing/race_logic.c)). Full build gate passed.
- [x] 6. Remove client-server-specific engine workarounds: deleted the bomb-kart guest guard, nonzero-player acceleration dispatch loop, and eight-pad item-scan rationale; restored the four-controller item scan while preserving the shared netplay Battle and ghost-controller paths (files: [`src/engine/objects/BombKart.cpp`](src/engine/objects/BombKart.cpp), [`src/player_controller.c`](src/player_controller.c), [`src/racing/actors_extended.c`](src/racing/actors_extended.c)). Full build gate passed.
- [x] 7. Remove launcher mode selection and stale menu documentation: removed the client-server flag and configuration writes from [`src/port/Game.cpp`](src/port/Game.cpp), retained the classic compatibility no-op, and updated the stale mode comment in [`src/port/ui/PortMenu.cpp`](src/port/ui/PortMenu.cpp). No default configuration entry for the removed CVar was found.
- [x] 8. Delete the three client-server launcher files: [`netplay/client_cs.bat`](netplay/client_cs.bat), [`netplay/host_cs.bat`](netplay/host_cs.bat), and [`netplay/cs_pair.bat`](netplay/cs_pair.bat).
- [x] 9. Update remaining launcher documentation: removed client-server instructions and input-packet diagnostics from [`netplay/README.txt`](netplay/README.txt), updated the shared launcher comment in [`netplay/common.bat`](netplay/common.bat), and removed the client-server comparison from [`netplay/classic_pair.bat`](netplay/classic_pair.bat). Kept the classic pairing commands unchanged.
- [x] 10. Update project memory: revised the fixed-mode decision in [`plans/multiplayer-plan.md`](plans/multiplayer-plan.md) and added retirement banners to the historical [`plans/client-server-plan.md`](plans/client-server-plan.md) and [`plans/netcode-architecture.md`](plans/netcode-architecture.md) documents.
- [x] 11. Verify the automated removal: searched active source and launchers for client-server symbols and flags, ran [`build_check.bat`](build_check.bat), confirmed all network self-checks pass, and reviewed the diff without committing.
- [x] 12. Removed stale experiment comments and the redundant local-slot name-tag check found in the follow-up audit; reran source searches and [`build_check.bat`](build_check.bat). The follow-up build passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
- [ ] 13. Manually test [`netplay/classic_pair.bat`](netplay/classic_pair.bat) for local steering, items, bumps, ranks, race end, Battle, and mid-race join.

## Verification
- [`build_check.bat`](build_check.bat:1) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED` after the follow-up cleanup.
- Tracked source, test, and launcher searches found no remaining client-server symbols or launch flags. Historical plan references and ignored local logs/settings remain documented above.
- The pre-existing [`libultraship`](libultraship) working-tree change was left untouched. No commit was created.

## Next step
Perform the manual classic LAN checklist. Automated implementation and follow-up verification are complete; manual gameplay verification remains pending.

## Open questions / blockers
- No scope blockers. Both peers must run the version 34 build; older builds are intentionally incompatible and will be rejected by the existing protocol handshake.
