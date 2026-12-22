# SpaghettiKart LAN multiplayer — current architecture and status

Documentation compaction: 2026-12-22. This is a source/status record, not a runtime test report.

## Fixed multiplayer rules

- **Classic host/client only.** Each machine drives its own kart and remote karts are inert puppets. The host owns the lobby roster, race lifecycle, shared events, progress ranks, and results. The retired client-server model is not part of this plan.
- **No N64-era culling/LOD.** Kart physics is not dropped by the old culling system; existing karts, objects, and actors are always enqueued, and highest-detail models are unconditional. Hardware frustum clipping still applies to genuinely off-screen geometry, with the far plane fixed at 10000.
- **Fixed race pacing.** A live net race uses two logic ticks per nominal 30 Hz outer-loop iteration (60 logic steps/s at nominal cadence). Presentation FPS is independent of logic and snapshot cadence; the saved game-speed setting is restored at race end.
- **Fixed puppet feel.** The base remote follow is 75%, with the existing bounded high-CC scaling in [`SpeedScaledFollowAlpha()`](../src/engine/network/NetPuppet.cpp:602). The puppet model-refresh request is unconditional.
- **Fixed shared gameplay rules.** While [`NetplaySessionActive()`](../src/engine/network/NetPuppet.cpp:92) is true, per-machine toggles cannot alter the shared world: item boxes always on; thwomps never marty; bomb karts never chase; no harder CPU; no classic rubber-banding toggle; wall collision stays on; moon jump inert; shells fire vanilla; and Kalimari/Toads traffic stays at the vanilla multiplayer defaults (trains 2 / carriages 5 / tender, 7 of each truck/bus/tanker/car). These options remain offline-only.
- The gameplay gates use the existing session bridge so one machine's local setting cannot create a different world for the other machines.

## Protocol and state architecture

- [`NetProtocol.h`](../src/engine/network/NetProtocol.h:3) defines the `S`/`K` packet framing and explicit little-endian payload serialization. The current [`kProtocolVersion`](../src/engine/network/NetProtocol.h:50) is **35**; peers must use the same version.
- [`TcpTransport.h`](../src/engine/network/TcpTransport.h:1) and [`TcpTransport.cpp`](../src/engine/network/TcpTransport.cpp:1) provide TCP sockets, the IO thread, and the mailbox. [`NetSession`](../src/engine/network/NetSession.h:58) runs on the game thread and owns the [`SessionState`](../src/engine/network/NetSession.h:30) lifecycle: Offline, Lobby, Racing, GpIntermission, and BattleResultHold. The host owns the roster and lifecycle; clients send requests, state, and events and receive host snapshots/relays.
- [`StartPayload`](../src/engine/network/NetProtocol.h:493), [`StatePayload`](../src/engine/network/NetProtocol.h:521), [`EventPayload`](../src/engine/network/NetProtocol.h:634), and [`HandoffPayload`](../src/engine/network/NetProtocol.h:617) carry start/grid state, kart snapshots, replicated events, and takeover briefings. Result and Grand Prix payloads carry authoritative standings and result metadata.
- [`NetPuppet`](../src/engine/network/NetPuppet.h:25) bridges the session to the engine grid: the local kart uses the camera slot and remote slots take over CPU karts. [`NetPuppet::UpdatePuppets()`](../src/engine/network/NetPuppet.cpp:2560) uses arrival-time interpolation, with no prediction or extrapolation; teleports and takeovers reset interpolation history.
- [`NetSession::Tick()`](../src/engine/network/NetSession.cpp:818) sends snapshots on the current approximately 60 Hz cadence. [`NetPuppet::SyncRanks()`](../src/engine/network/NetPuppet.cpp:1930) computes the host progress order and stamps it into state; [`NetPuppet::SyncItems()`](../src/engine/network/NetPuppet.cpp:3363) and [`NetPuppet::ApplyRemoteItems()`](../src/engine/network/NetPuppet.cpp:3911) replicate item events. [`NetPuppet::ApplyPendingHandoff()`](../src/engine/network/NetPuppet.cpp:2432) and [`NetPuppet::HandLostKartToAI()`](../src/engine/network/NetPuppet.cpp:3847) handle mid-race takeover and departure hand-back.

## Implemented source capabilities

- LAN lobby host/join, roster, ready/character/track/CC selection, persistent player names, start synchronization, AI fillers, pause restrictions, and disconnect recovery.
- Classic racing with puppet karts, name tags, race HUD/feed/minimap, item replicas/throws/hits/effects, shared kart-bump events, host progress ranks, spectator mid-race takeover, and AI hand-back.
- Battle, normal/mixed Grand Prix, results, podium/finale, and late-join replay are implemented in source. Their current details and verification are kept in [`net-battle-plan.md`](net-battle-plan.md:1), [`net-grand-prix-plan.md`](net-grand-prix-plan.md:1), and [`net-mixed-grand-prix-plan.md`](net-mixed-grand-prix-plan.md:1).
- Current CC-speed and classic contact/pose behavior are kept in [`cc-speed-plan.md`](cc-speed-plan.md:1) and [`classic-contact-plan.md`](classic-contact-plan.md:1), rather than duplicated here.

## Build and verification status

- **Build command (not run for this edit):** from the repository root run [`build_check.bat`](../build_check.bat:1). It builds the Release `Spaghettify` target and runs [`tests/net_selfcheck.cpp`](../tests/net_selfcheck.cpp:1) with [`NetFeed.cpp`](../src/engine/network/NetFeed.cpp:1); the success line is `BUILD+SELFCHECK OK`.
- **Source status:** the capabilities above are present in current source. **Build status:** no build or self-check was run during this documentation-only compaction; earlier green results are historical, not a new verification of this tree.
- **Runtime/visual status:** current same-build two-rig and visual checks remain pending where recorded. Detailed CC/contact checks are in [`cc-speed-plan.md`](cc-speed-plan.md:16) and [`classic-contact-plan.md`](classic-contact-plan.md:15); Battle/GP checks are in their compact plans. Canonical complaints and statuses remain in [`bugfixes.md`](bugfixes.md:1) and [`bugfix-client-disconnect-results.md`](bugfix-client-disconnect-results.md:1). Historical owner runs and log excerpts are not current sign-off.
- The kart-contact/bump diagnostic caveat remains a verification item in [`classic-contact-plan.md`](classic-contact-plan.md:15), not a verified runtime fix.

## Next step

Run the pending same-build two-rig/visual checks using the compact feature plans and canonical bug log. Do not reopen the retired client-server design or duplicate old bug investigations and test checklists. No source, launcher, submodule, or unrelated plan changes are part of this compaction.
