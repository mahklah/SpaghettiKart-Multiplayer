# Classic contact and puppet pose — implemented; current LAN verification pending

## Current decisions and implementation
- Classic netplay is the shipping model; the retired client-server design is recorded in [`remove-client-server.md`](remove-client-server.md:1). Each machine drives its own kart and remote karts are puppets.
- [`NetPuppet::UpdatePuppets()`](../src/engine/network/NetPuppet.cpp:2560) uses a fixed 75% follow and [`SpeedScaledFollowAlpha()`](../src/engine/network/NetPuppet.cpp:602) for bounded high-speed tightening. Remote poses are interpolated between the previous and newest snapshots using [`mIntervalMs`](../src/engine/network/NetPuppet.h:267) and [`mArrivalMs`](../src/engine/network/NetPuppet.h:268), measured in milliseconds. There is no prediction or extrapolation; teleports/takeovers reset interpolation history.
- The one-packet-interval lag is the accepted trade-off for removing the earlier pulsing/rubber-banding behavior. A late packet can stretch an interval; a deeper buffer is a possible future smoothing upgrade, not implemented work.
- [`ItemEvent::KartBump`](../src/engine/network/NetProtocol.h:309) shares contact reactions through the existing event stream. [`KartBumpWindowOpen()`](../src/engine/network/NetProtocol.h:128) deduplicates an unordered slot pair for 30 ticks; receivers apply the local bump visual/sound without writing positions in [`NetPuppet::ApplyRemoteItems()`](../src/engine/network/NetPuppet.cpp:3961).
- [`RaceManager::PostInit()`](../src/engine/RaceManager.cpp:105) removes bomb-kart objects for netplay Grand Prix races after track spawn and before the first tick. Offline Versus behavior is unchanged.

## Completed historical work
- The earlier snapshot-delta and velocity-predictor experiments were superseded by arrival-time interpolation; the millisecond span correction addressed the frame-rate-dependent freeze/jump failure.
- Historical rig runs on 2026-12-02/03 recorded improved puppet steps and favorable owner feedback, including acceptance of a residual offset. Those runs were rig evidence, not a current two-machine sign-off.
- Self-check coverage includes interpolation and bump rules in [`TestPuppetPredict()`](../tests/net_selfcheck.cpp:806) and [`TestKartBump()`](../tests/net_selfcheck.cpp:1028). Earlier entries recorded successful builds; this documentation-only compaction did not rerun them.

## Current source caveat and unresolved verification
- **Source review, not runtime-verified:** [`NetLogKartContact()`](../src/engine/network/NetPuppet.cpp:732) returns early when [`gNetPuppetDebug`](../src/engine/network/NetPuppet.cpp:734) is disabled, and shared bump emission currently occurs later in that same function. Verify contact/bump behavior with diagnostics both enabled and disabled before calling the current path fully verified.
- Owner/main agent must run a current same-build verification pass: use [`pair.bat`](../netplay/pair.bat:1) for same-PC checks, or [`host.bat`](../netplay/host.bat:8) and [`client.bat`](../netplay/client.bat:10) for the required two-PC LAN pass. Check steering, pose stability, contact agreement, shared bump visuals/sounds in both directions, duplicate suppression, late packets/respawns/takeovers, and Grand Prix bomb removal versus unchanged offline Versus.
- No build or runtime verification was performed for this compaction. Historical measurements and owner feedback must not be treated as current runtime verification.
