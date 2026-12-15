# Multiplayer CC speed — host-chosen, 150 default

Owner request 2026-12-11: expose the engine-class speed as a **multiplayer** option,
default **150**, so a net race can be run at e.g. 200 or 100 CC without editing
single-player settings.

## What already exists (verified in code, not assumed)

- The speed knob itself is already implemented and already interpolates:
  [`spawn_players.c:116`](../src/spawn_players.c:116) rewrites `topSpeed`, `unk_084`,
  `unk_088`, `unk_210` from a lerp anchored on the `CC_50` and `CC_150` columns, and
  [`code_80005FD0.c:1969`](../src/code_80005FD0.c:1969) applies the same lerp to the
  four CPU target-speed tables. Both read `gEnableCustomCC` + `gCustomCC` directly.
- UI already exists for single player: [`PortMenu.cpp:399`](../src/port/ui/PortMenu.cpp:399),
  slider 0-1000, step 10, default 150.
- **The bug this fixes today:** both call sites read the **local** config, so two
  netplay machines with different `gCustomCC` values race at different top speeds.
  Netplay pins `gCCSelection = CC_150` at [`NetPuppet.cpp:1820`](../src/engine/network/NetPuppet.cpp:1820),
  so nothing host-side ever corrects it.

## Why the value must ride in `StartPayload`

`Start` is the only packet that arms a race on every machine, and it is already
carrying exactly this class of frozen-per-race data: the grid mask, the CPU count
and the GP race index. The scene spawn (`setup_race` -> `spawn_player`) runs a frame
or more after `HandleStart`, because the session tick precedes the puppet tick
([`Game.cpp:1011`](../src/port/Game.cpp:1011)) and the puppet tick is what sets
`gGamestateNext = RACING`. So a value adopted in `HandleStart` is always in place
before the grid is built — for the first race, for every GP hot-swap, and for a
mid-race takeover, whose replay at [`NetSession.cpp:337`](../src/engine/network/NetSession.cpp:337)
must carry it too.

```mermaid
flowchart LR
  U[Host slider 150 default] --> S[NetSession mCcSpeed]
  S --> P[StartPayload ccSpeedTenths]
  P --> C[HandleStart adopts it]
  C --> D[NetCcSpeedOverride]
  S --> D
  D --> K[spawn_players kart stats]
  D --> A[CPU target speeds]
  L[local gCustomCC] --> D
```

## Design

### 1. Wire — protocol v22 -> v23

Append `uint16_t ccSpeedTenths` to the **end** of `StartPayload`
([`NetProtocol.h:419`](../src/engine/network/NetProtocol.h:419)) and add one line to
`Write`/`Read` ([`NetProtocol.h:815`](../src/engine/network/NetProtocol.h:815),
[`NetProtocol.h:824`](../src/engine/network/NetProtocol.h:824)). Appending keeps the
existing aggregate initialisers in the self-check valid. Integer tenths, never a
`float`, per this header's stated rule. Range 50..1000 fits in `uint16` at tenths
(10000 < 65535).

Bump `kProtocolVersion` to 23 at [`NetProtocol.h:30`](../src/engine/network/NetProtocol.h:30).
Both machines must run the new build; an old peer is rejected at the handshake, same
as every prior bump.

### 2. Session — host-owned, frozen per race

- `float mCcSpeed = 150.0f;` next to `mCpuCount` ([`NetSession.h:399`](../src/engine/network/NetSession.h:399)).
- `void SetCcSpeed(float)` — host only, clamp 50..1000, refuse outside `SessionState::Lobby`
  so a guest's card cannot change mid-race. Same shape as `SetCpuCount`
  ([`NetSession.cpp:1262`](../src/engine/network/NetSession.cpp:1262)).
- `float CcSpeed() const` — readable on both roles.
- Fill it in both `StartPayload` construction sites: `StartRace`
  ([`NetSession.cpp:234`](../src/engine/network/NetSession.cpp:234)) and the takeover
  replay ([`NetSession.cpp:337`](../src/engine/network/NetSession.cpp:337)).
- Adopt it in `HandleStart` ([`NetSession.cpp:879`](../src/engine/network/NetSession.cpp:879)).

**Zero is not a speed.** A zero-initialised payload (the self-check's old-style
`StartPayload` assertions, [`net_selfcheck.cpp:229`](../tests/net_selfcheck.cpp:229))
must not be read as 0 CC: `ccSpeedTenths == 0` means "not stamped", keep 150.

### 3. One decision point, two call sites

New `extern "C" float NetCcSpeedOverride(void)` in `NetPuppet.cpp`, beside
`NetplaySessionActive`. Returns:

1. the session's `CcSpeed()` while a net race is live — the host's number on every
   machine, including the host;
2. otherwise, the local `gEnableCustomCC` / `gCustomCC` pair, exactly as today;
3. otherwise `-1.0f` meaning "vanilla tables".

Declared in [`spawn_players.h:9`](../src/spawn_players.h:9) next to
`NetplayRowForGridIndex` — the only header both call sites already include
([`spawn_players.c:6`](../src/spawn_players.c:6),
[`code_80005FD0.c:33`](../src/code_80005FD0.c:33)). Declare it inside a proper
`extern "C"` guard, because the existing two declarations in that header are the
documented C2732 mismatch at [`NetPuppet.cpp:62`](../src/engine/network/NetPuppet.cpp:62)
— do not repeat it.

Then swap the gate at both sites and pass the resolved number into the existing
lerp instead of `CVarGetFloat("gCustomCC", 150.0f)`. The interpolation maths is
untouched; only where the scalar comes from changes:

- [`spawn_players.c:116`](../src/spawn_players.c:116) ... [:133](../src/spawn_players.c:133)
- [`code_80005FD0.c:1969`](../src/code_80005FD0.c:1969) ... [:1995](../src/code_80005FD0.c:1995)

Offline is byte-identical: `-1` skips the override block, and an enabled local
custom CC resolves to the same CVar value as before.

### 4. UI — host only

In the lobby host block, beside the CPU slider
([`MultiplayerWindow.cpp:312`](../src/port/ui/MultiplayerWindow.cpp:312)):

- `ImGui::SliderInt("CC speed", &cc, 50, 1000, "%d CC")`, step 10, default 150.
- Persist as `gMultiplayer.CcSpeed`, restored once per hosted session with the same
  role-change latch the CPU count uses ([`MultiplayerWindow.cpp:294`](../src/port/ui/MultiplayerWindow.cpp:294)).
- Guests see it read-only or not at all — the host owns it, like the CPU count.

A **separate** `gMultiplayer.CcSpeed` (not a rebind of `gCustomCC`) keeps single-player
custom CC and netplay independent: a player can race netplay at 200 while their
offline custom CC stays where it was. No save/restore dance around races.

## Edge cases that must be handled

- **Default 150 is exactly vanilla.** At x = 150 the existing lerp returns the
  `CC_150` column by construction, so an untouched slider changes nothing even though
  `gEnableCustomCC` may be off on one machine and on at 150 on the other.
- **GP races** re-arm `Start` for every track, so the value rides each race; no
  per-race state to carry in `NetSession`.
- **Mid-race takeover** must stamp it in the replay at `NetSession.cpp:337`, or the
  joiner races the field at a different speed until the next race.
- **Host with local custom CC but slider at 150** races at 150 — the host's slider is
  the truth, not its offline setting.
- **Client-range validation:** clamp again where the number becomes physics. `Start`
  is host-stamped, but it is a wire read at a trust boundary.

## Work order

1. `NetProtocol.h`: field, `Write`/`Read`, version 23.
2. `NetSession`: field, setter with Lobby gate, getter, both `StartPayload` fills,
   `HandleStart` adoption with the zero guard.
3. `spawn_players.h`: declare `NetCcSpeedOverride` with correct C linkage.
4. `NetPuppet.cpp`: implement the three-way resolver beside `NetplaySessionActive`.
5. `spawn_players.c` + `code_80005FD0.c`: swap the gate, reuse the lerp verbatim.
6. `MultiplayerWindow.cpp`: host slider + persistence + restore latch.
7. `tests/net_selfcheck.cpp`: round-trip `ccSpeedTenths`, assert
   `kProtocolVersion >= 23`, assert a zero payload stays distinguishable from a
   stamped 150.
8. `plans/multiplayer-plan.md`: record the option, the host-authority rule and the
   default-150 no-op property.

## Verification

- `build_check.bat` -> `BUILD+SELFCHECK OK` (both gates, per the build note at the top
  of [`multiplayer-plan.md:3`](multiplayer-plan.md:3)).
- Both instanced builds from [`netplay/classic_pair.bat`](../netplay/classic_pair.bat)
  must report the same `kProtocolVersion`; an old peer must be rejected, not
  silently misparsed.
- Rig pass: host sets 200 CC -> straight-line speed is equal on both machines; host
  sets 100 CC -> same; host leaves 150 -> indistinguishable from the previous build.
- Host with `gEnableCustomCC` off and slider 200 must beat a client whose local
  custom CC is 50 and on — this is the case that is broken today.

### 5. Puppet follow scales with speed (high-CC smoothing)

Exposing high CC surfaced a pre-existing ceiling in the puppet layer, not a new bug.
The position follow step in `UpdatePuppets`
([`NetPuppet.cpp:2428`](../src/engine/network/NetPuppet.cpp:2428)) moved a kart a fixed
fraction (`followAlpha`) of the gap to its target per frame. The gap a kart falls behind
grows with its speed, so at 1000 CC (~6.7x vanilla) the drawn kart lagged further each
frame and the error only resolved when the next snapshot landed - a visible catch-up
snap (the "host blinking on the client" report). The snapshot interpolation itself is
already speed-agnostic (time-based over the observed packet interval), so only the
follow fraction needed to become speed-aware.

Fix: `SpeedScaledFollowAlpha(baseAlpha, speed)` beside `kFollowAlpha`
([`NetPuppet.cpp:288`](../src/engine/network/NetPuppet.cpp:288)). The follow fraction is
scaled by the kart's reported speed (`mTargetSpeed`, 16.16) over a reference of
`kFollowSpeedRef = 4.0f` units/frame (~vanilla 150 CC top speed). The scale is **floored
at 1.0**, so a kart at or below the reference follows exactly as today - vanilla races
are byte-identical - and only a kart moving *faster* than the reference gets a
proportionally tighter follow, keeping the per-frame error bounded at any CC. Clamped at
4x on the scale and 1.0 on the fraction so a teleport-ish spike can never yank or
overshoot the target. Pinned by `TestSpeedScaledFollow` in
[`net_selfcheck.cpp`](../tests/net_selfcheck.cpp).

### 6. Puppet karts bypass the camera-cone render gate

The 50 CC test exposed a second, separate symptom: "I cannot see the kart racing
behind me, even though the client does see me right in front." The puppet tracking
logs proved the pose was healthy (`rawerr` max 23, `follow=100`), so this was not a
desync - it was the render cull. `init_render_player`
([`render_player.c:222`](../src/render_player.c:222)) only enqueues a kart for drawing
when vanilla's camera-cone test (`UNK_002_UNKNOWN_0x2`, set by
`check_player_camera_collision`) passes. A puppet's pose is only as fresh as the wire,
so when it lags - interpolation buffer, a late packet - the cone test can drop it from
the render list exactly while it is beside or behind the local driver. Classic
netplay's asymmetry (each machine draws its own kart in front, the remote puppet is the
one that can drop out) made it one-directional.

Fix: puppets (`NetIsPuppetPlayer`) bypass the cone gate and are always enqueued; the
frustum still clips what is genuinely off screen. Offline `NetIsPuppetPlayer` is 0, so
this is byte-identical to before. This is the same class of fix as the client-server
physics exemption at [`render_player.c:210`](../src/render_player.c:210): a netplay
kart cannot be treated as a pure render optimisation, because another machine depends
on it being present.

### 7. CC-honest digital speedometer in netplay

The analog speedometer is single-player only by construction: its draw gate
([`code_80057C60.c:739`](../src/code_80057C60.c:739)) requires `D_801657E6`, which only
the R-cycle handler sets, and that handler's speedometer branch lives under
`case 1:` of `switch (gPlayerCountSelection1)` — netplay is `gPlayerCountSelection1 == 2`.
The needle feed (`func_8005C360`) is likewise only called from the `SCREEN_MODE_1P`
branch, so in netplay the needle never moves. The analog dial also cannot exceed its
physical arc, so it cannot honestly show a 1000cc top speed (~1.8x the 150cc value).

The digital readout (`gEnableDigitalSpeedometer`) is the honest vehicle. Two changes:

- **CC-honest number:** `NetCcSpeedDisplayFactor()`
  ([`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp)) returns the ratio of the
  CC-scaled top speed to the 150cc top speed, using the same CC_50=290 / CC_150=320
  lerp the grid uses. 1.0 at 150cc (byte-identical readout), ~1.80 at 1000cc.
  `render_digital_speedometer` multiplies its raw `speed * 12` by this factor.
- **Netplay draw:** [`code_80057C60.c`](../src/code_80057C60.c) draws the digital
  readout during a net race when the cvar is on, bypassing the 1P-only `D_801657E6`
  gate. Offline behaviour is unchanged.

Pinned by `TestCcSpeedDisplayFactor` in [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp).

**Placement (owner request):** the readout moved from the vanilla bottom-right slot
(270,224, cramped on a high-res display) to a clean whole-number centred at the top
middle of the 320x240 screen (`print_text1_center_mode_1(SCREEN_WIDTH/2, 16, ...)`),
clear of the lap counter / timer. `gEnableDigitalSpeedometer` is enabled by default in
both netplay instance configs so it shows without a menu trip; the single-player
behaviour (R-cycle gated, bottom-right) is unchanged.

## Deliberate ceilings (ponytail)

- **Speed only, not full CC mapping.** Custom CC overrides kart stats and CPU target
  speeds; track-side CC variants still follow the pinned `CC_150` — Thwomp count in
  [`BowsersCastle.cpp:162`](../src/engine/tracks/BowsersCastle.cpp:162), the Choco
  Mountain 50 CC guardrail ([`ChocoMountain.cpp:141`](../src/engine/tracks/ChocoMountain.cpp:141)),
  Moo Moo Farm ticks and the vehicle speeds in [`ToadsTurnpike.cpp:153`](../src/engine/tracks/ToadsTurnpike.cpp:153).
  That is exactly the existing offline custom-CC behaviour, so it is consistent, not
  new. Upgrade path: route those `gCCSelection` reads through a resolved class value.
- **No per-player CC.** One number for the whole field; a mixed-class race is not
  modelled and the engine has no per-kart class concept.
- **No reinterpretation of `gCCSelection`.** It stays `CC_150`; the override is a
  scalar on top, which keeps every `switch (gCCSelection)` in the engine untouched.
