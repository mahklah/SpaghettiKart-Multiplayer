# Multiplayer CC speed — implemented; LAN verification pending

## Current status
- Normal net races use one host-selected value, default **150**. The current host UI is a fixed-choice combo (50, 100, 150, 200, 300, 500, 700, 1000), not the former continuous slider; values above 150 are marked experimental. See [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:626).
- The host stamps [`StartPayload.ccSpeedTenths`](../src/engine/network/NetProtocol.h:513) on normal starts and takeover replay. Start handling treats zero as 150 and clamps to 50–1000 in [`NetSession.cpp`](../src/engine/network/NetSession.cpp:1326). [`NetSession::SetCcSpeed()`](../src/engine/network/NetSession.cpp:1812) is host-only and clamps values.
- [`NetCcSpeedOverride()`](../src/engine/network/NetPuppet.cpp:118) returns the session value during a live net race and otherwise preserves offline custom-CC behavior. [`spawn_players.c`](../src/spawn_players.c:123) and [`code_80005FD0.c`](../src/code_80005FD0.c:1985) reuse the existing kart/CPU lerp; Battle skips that override to retain [`CC_BATTLE`](../src/spawn_players.c:120).
- The protocol field was introduced as v23, but the current [`kProtocolVersion`](../src/engine/network/NetProtocol.h:50) is **35**. Do not use the old work order or protocol bump as instructions.

## Completed work and findings
- Host setting is persisted as [`gMultiplayer.CcSpeed`](../src/port/ui/MultiplayerWindow.cpp:637), restored with role-change handling, and shown read-only to guests in [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:667).
- High-CC follow uses [`SpeedScaledFollowAlpha()`](../src/engine/network/NetPuppet.cpp:602): no tightening at or below the reference speed, bounded tightening at high speed, and no overshoot.
- The digital speedometer is CC-scaled by [`NetCcSpeedDisplayFactor()`](../src/engine/network/NetPuppet.cpp:141), drawn at top center by [`render_digital_speedometer()`](../src/render_objects.c:2515), and drawn during netplay when its existing option is enabled by [`code_80057C60.c`](../src/code_80057C60.c:746).
- Scope remains one value for the whole field; there is no per-player CC and no reinterpretation of [`gCCSelection`](../src/engine/network/NetPuppet.cpp:2359). Track-side CC variants remain unchanged.
- [`multiplayer-plan.md`](multiplayer-plan.md:296) records the feature as code done with LAN test pending. Self-check coverage exists in [`TestCcSpeedDisplayFactor()`](../tests/net_selfcheck.cpp:988) and [`TestSpeedScaledFollow()`](../tests/net_selfcheck.cpp:943), plus the start-field round-trip in [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp:251).

## Unresolved verification
- Owner/main agent must run the two-machine, same-build race checks: matching speed at 150/100/200 CC, host choice overriding different offline settings, GP and mid-race takeover inheritance, unchanged Battle physics, and acceptable high-CC puppet/HUD behavior.
- No build or runtime verification was performed for this documentation-only compaction; historical plan text is not a current test result.
