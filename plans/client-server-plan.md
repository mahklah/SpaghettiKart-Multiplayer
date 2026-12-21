# Client-server netplay: host simulates all karts, clients send input

> **Retired 2026-12-21:** This document is historical. The client-server model and
> its implementation were removed; see [`plans/remove-client-server.md`](remove-client-server.md).

Owner decision 2026-11-30: after the puppet (each-side-authoritative) model kept
producing "Mario in front on one screen, Luigi in front on the other" and "the bump
registers for one player and not the other", we move to **full client-server**: the
host runs the simulation for every kart; clients transmit controller input and
render received state. This is the correctest model and reuses the host-relay
pattern the item system already runs on.

## Why the current model cannot be tuned out

Today each machine is authoritative over its **own** kart's physics; the peer kart
is a "puppet" — [`NetPuppet.cpp:1656`](../src/engine/network/NetPuppet.cpp) strips
`PLAYER_CPU|PLAYER_HUMAN` so it skips movement physics, and its position is driven
by [`NetPuppet.cpp:1821`](../src/engine/network/NetPuppet.cpp)
`pos += (target − pos) * kFollowAlpha(0.25)`, with `target` = last snapshot + one
interval of extrapolation ([`:1794`](../src/engine/network/NetPuppet.cpp)).

Consequences, all measured (tools/puppet_diff.ps1):
- Peer placement error grows with speed: ~1 unit parked → **mean 20, max 131** at
  spd ≥ 3.5 (≈68 ms of travel vs a ~33 ms snapshot interval).
- Every interaction is resolved **locally against the puppet's extrapolated
  position** ([`:2058`](../src/engine/network/NetPuppet.cpp)). Two machines resolve
  the same bump against two different positions → asymmetric hits. No constant fixes
  this; it is two divergent worlds.

Client-server removes the divergence at the root: one simulation, so one truth.

## The seams that make this tractable (already in the codebase)

This is a large change, but the codebase is unusually ready for it:

1. **Provider injection is the established pattern.** `NetSession` already accepts
   `std::function` hooks —
   [`SetStateProvider`](../src/engine/network/NetSession.h),
   `SetHandoffProvider`, `SetGhostProvider`, `SetTakeableProbe`, `SetModsetHash`.
   The engine and the net layer are already decoupled through callbacks. We add
   `SetInputSink` (host side) and an input-send hook (client side) the same way.
2. **Input has a single clean seam.**
   [`update_controller(index)`](../src/main.c) fills
   `gControllers[index]` every frame; the entire sim reads pads from
   [`gControllers[]`](../src/main.c). Injecting remote input = write the remote
   player's `gControllers[]` slot on the host, before the sim steps.
3. **Slot↔playerId bijection exists.**
   [`SlotForPlayerId`](../src/engine/network/NetPuppet.cpp) /
   `SlotToPlayerId` already map roster slots to `gPlayers[]` indices.
4. **A shared tick order exists.**
   [`push_frame()`](../src/port/Game.cpp): `thread5_iteration()` (the sim) →
   `NetSession::Tick()` → `NetPuppet::Tick()`. Input must be drained **before** the
   sim step, so the ordering point is at the top of the frame.
5. **Item system is already host-relayed.**
   [`ItemEvent`](../src/engine/network/NetProtocol.h) (Pickup/Use/Hit/Equip/Stow/
   BooSteal/Consume) with host deciding item ids. Host-authoritative items extend
   naturally once the host also owns the karts.
6. **Shared RNG seed** is already on the wire
   ([`StartPayload.seed`](../src/engine/network/NetProtocol.h)) — needed so the
   host's item-box spawns, etc., match what clients render.

## What client-server means concretely

```mermaid
flowchart TD
    subgraph C[Client machine]
      CI[local controller] --> CS[send Input packet]
      CS --> CQ[receive State broadcast]
      CQ --> CI2[extrapolate or interpolate all karts]
      CI2 --> CR[render all karts as remote-puppets + own kart]
    end
    subgraph H[Host machine]
      HQ[receive Input per remote slot] --> HI[write gControllers slot]
      HI --> SIM[run full sim: all karts, collisions, items]
      SIM --> HB[broadcast State of all karts]
    end
    CS -->|Input| HQ
    HB -->|State| CQ
```

- **Host:** for each remote slot, write the latest received input into that
  player's `gControllers[]` before the sim. The host's own kart uses its local pad.
  All karts are `PLAYER_HUMAN`/`PLAYER_CPU` on the host (real physics, real
  collisions). Host broadcasts full state of every kart each tick (or every N).
- **Client:** does **not** run kart physics. It sends its input, receives the host's
  state for every kart (including its own), and renders. Its own kart is rendered
  from host state — accept ~1 RTT of input latency, optionally with **client-side
  prediction + reconciliation** as a later refinement.

## Honest costs

- **Input latency for the local player.** Today your own kart is zero-latency; here
  it round-trips to the host. On LAN (~1–5 ms) this is negligible. **Prediction is
  the mitigation** and is explicitly deferred to a later phase (Phase 4) so we do
  not build it speculatively.
- **Bandwidth scales with karts, not players.** Host broadcasts N kart states every
  tick regardless of who sent input. Fine for 8 karts on LAN.
- **Biggest blast radius:** [`NetPuppet`](../src/engine/network/NetPuppet.cpp) is
  ~2,900 lines of two-way puppet logic (each side owning its kart). Client-server
  inverts this. We do it behind a cvar so the working puppet path stays until the
  new path proves out.

## How shipping racing games do exactly this

The symptoms (everyone must see the same world, bumps must be fair) are the reason
the genre converged on one pattern, not on "accept lag" or "pure peer
extrapolation". Three layers, always together:

1. **Authoritative simulation** (server or host): one machine decides positions and
   collision outcomes. This is what kills "I bumped him / he didn't". Our Phases 1-3.
2. **Client-side prediction of your own kart:** the client runs your kart from your
   local input immediately (so driving feels instant), then quietly snaps back to
   the server's verdict. This is what kills the "my own car feels underwater"
   latency of naive client-server. Our Phase 4.
3. **Entity interpolation of everyone else:** render remote karts smoothly between
   the authoritative snapshots rather than at raw snapshot positions. We already
   interpolate visuals between fixed logic ticks
   ([FrameInterpolation.cpp](../src/port/interpolation/FrameInterpolation.cpp)), so
   this is native to the codebase's shape.

Plus one mechanism for *fair collisions specifically*, used by competitive racers
(Rocket League, iRacing, competitive shooters):

4. **A small symmetric input-delay tick buffer.** Every player's input is held ~1-2
   fixed ticks so all inputs for a given tick arrive before the authoritative
   sim resolves that tick. Everyone plays a few ms in the past, so the host has
   *everyone's* input for the same frame and collisions are computed from a single
   consistent world. Prediction (layer 2) hides the delay, so it isn't felt.

Real-world anchors: **Mario Kart itself** avoids true online collisions precisely
because the peer-extrapolation model we currently have cannot make them fair (it
runs ghosts instead). **iRacing** is authoritative + lockstep with input delay and a
deterministic fixed-timestep sim. **Rocket League** is authoritative + local
prediction + input delay. The peer model we have now is the "arcade local
multiplayer ported to online" tier, which is exactly where we are and why it breaks
on contact.

## Why our phasing is safe, and one thing that is NOT a problem

- **We do NOT need cross-machine determinism.** Because only the host simulates
  (Phases 1-3), the physics never has to match bit-for-bit across machines. That
  sidesteps the hardest class of the standard model (iRacing-style lockstep). Client
  prediction later only needs our own physics to be *close* to the host's for
  ~1 RTT, which it trivially is (same code).
- **LAN vs internet decides whether layers 2 and 4 are needed yet.** On LAN
  (RTT ~1-5 ms, sub-frame) naive authoritative is genuinely fine: your own car is
  <1 frame behind, collisions resolve with negligible visible disagreement. So
  LAN-first without prediction is playable and honest. On internet (30-80 ms) the
  prediction-reality gap becomes visible and layers 2 and 4 earn their keep. They
  are kept as clean extension points, not built speculatively.
- The existing fixed-logic-tick / visual-interpolation split means tick-stamped
  input and interpolated remote rendering fit the engine rather than fight it.

## Phasing (each phase independently verifiable on the 2-machine rig)

Sequenced so we never fly blind: every phase keeps the game shippable and keeps the
existing puppet path intact behind a cvar until its replacement is proven.

- **Phase 0 — groundwork, no behaviour change.** Add `PacketType::Input`,
  `InputPayload{slot, buttons, rawStickX, rawStickY, frameSeq}` to
  [NetProtocol.h](../src/engine/network/NetProtocol.h). Add `SetInputSink` on the
  host session and an input-send hook on the client. Wire client→host input
  packets end-to-end and just **log** them on the host. Prove input arrives,
  in order, with the right slot, using a counter in the log. No gameplay effect.
- **Phase 1 — host consumes remote input.** Behind `gNetClientServer`, on the host,
  write the latest `InputPayload` for each remote slot into `gControllers[slot]`
  before the sim step (reuse `SlotForPlayerId`). Host runs all karts with real
  physics. Verify: host sees a guest kart driven by guest input (it moves, steers).
- **Phase 2 — clients stop simulating, render host state.** On the client, skip the
  local physics for all karts and drive every kart (self included) from the host's
  `StatePayload`, reusing the puppet render/extrapolation code but now for the
  **local** kart too. Verify with tools/puppet_diff.ps1: the two screens must now
  agree on positions (the "who's in front" argument disappears) because both render
  the same host numbers.
- **Phase 3 — interactions become host-side only.** Move item pickup/use/hit
  resolution to the host (it already owns item ids); clients only render replicas.
  With one sim, a bump now happens once, identically, for everyone. Verify: bumping
  registers identically on both screens — the exact symptom that motivated this.
- **Phase 4 (internet-robustness; LAN-first so deferred) — client-side prediction
  + interpolation.** Predict the local kart from local input, reconcile to host
  state, smooth the residual; interpolate remote karts between snapshots rather than
  drawing raw snapshot positions. Restores the instant feel and smooths peers at
  internet RTT. NOT needed to feel right on LAN (sub-frame RTT). Extension point:
  client-side local physics for the own kart, reconciled to the host verdict.
- **Phase 5 (internet-robustness) — symmetric input-delay tick buffer.** Hold each
  slot's input 1-2 fixed ticks so the host resolves every tick with all players'
  input present, making collisions fair at internet RTT; hidden by Phase 4
  prediction. Skip entirely if we only ever target LAN.

## Kill switch / rollback

`gNetClientServer` selects the model at race start. The puppet path
([NetPuppet.cpp](../src/engine/network/NetPuppet.cpp)) is not deleted until Phase 3
is validated on the rig; then it can be retired in a cleanup pass. Offline is
unaffected (no session → local `gControllers` as today).

## Phase 0 — landed 2026-11-30 (log-only, no gameplay change)

Protocol **v16** (both machines must run the same build; an old peer is rejected
with "Client protocol mismatch" rather than silently mis-parsing).

- [`NetProtocol.h`](../src/engine/network/NetProtocol.h): `PacketType::Input = 18`,
  `InputPayload{slot, rawStickX, rawStickY, button, buttonPressed, buttonDepressed,
  stickDirection, stickPressed, seq}` + its explicit `Write`/`Read`. The field set
  mirrors the subset of `struct Controller` the race driver path reads, so Phase 1
  writes it onto a `gControllers` slot without a second protocol bump.
- [`NetSession`](../src/engine/network/NetSession.cpp): client sends Input at
  `kStateIntervalMs` (33 ms, the same seam as State) whenever Racing; host's
  `HandleInput` **logs only**. Attribution uses `SlotOfPeer(peer)`, never the slot
  the packet claims — a client cannot drive someone else's kart by lying, and
  Phase 1 inherits that guard. Logging is filtered to pad-active or forward
  sequence skips, and gaps are forward-only so a client restarting its `seq` from 0
  is not reported as a loss.
- [`NetPuppet`](../src/engine/network/NetPuppet.cpp): `SetInputProvider` reads
  `gControllers[0]` — the exact pad the local sim consumed this tick — with a
  lambda-local monotonic counter; cleared on session teardown with the other
  providers.
- [`tests/net_selfcheck.cpp`](../tests/net_selfcheck.cpp): round-trips Input and
  pins that a full-left stick arrives as **-12345**, not 53191. Sticks travel as
  `u16` and re-read as `int16`; inverting that would flip every client's steering in
  Phase 1 and could not be spotted from the host alone.

Not exercised by the solo test: `mSoloTest` runs as `Role::Host`, and Input is
client-only, so **the 2-machine rig is the only way to see this traffic**.

### Rig check that gates Phase 1

Start a host + client race. On the **host's** log, while the guest holds a
direction or item button, `[NetInput] slot=… seq=… stick=(x,y) btn=…` lines appear
and move with the guest's pad; `gap=0` and `seq` advances ~1 per packet. If those
lines never appear, the send is not firing (wrong role/state/provider) and Phase 1
must not start until it does.

## Phase 1 design (researched, NOT yet implemented) — and why it waits for the gate above

Read the engine's actual input path rather than assumed it. Findings that size the
work honestly:

- **Feeding a remote pad is viable.** [`func_80028F70`](../src/player_controller.c)
  ("Player controller") runs the controller routine for **all `NUM_PLAYERS`** in both
  the default (1P) and splitscreen branches, passing `camera1` and the player's own
  index in both. The human route
  ([`func_80027EDC`](../src/player_controller.c) → `WhatDoesThisDo`) is keyed on
  `playerId`, and `gControllers[pid]` drives player `pid` the same way splitscreen
  proves it does for player 2. So marking a host-side guest kart `PLAYER_HUMAN` and
  writing its `gControllers[pid]` each pad-refresh drives it with real physics — the
  plan's premise holds, and steering is the player's own heading, not player 1's.
- **The correct seam is the end of `read_controllers()`** in
  [`main.c`](../src/main.c), not `push_frame()`. The sim consumes pads *inside*
  `thread5_iteration`, which runs **before** `NetSession::Tick` drained the socket,
  so applying pads after `NetSession::Tick` would be a frame late. `read_controllers`
  is the single place all pads are refreshed each frame and the sim then reads them.
- **The hard part is not the pad write — it is the coupling the puppet layer built.**
  Flipping the host to own a guest's physics means, for a guest slot: (a) stop
  UpdatePuppets claiming it — the gate is
  [`NetPuppet.cpp:1667 hostDrivesIt`](../src/engine/network/NetPuppet.cpp) and the
  claim at `:1679` that strips `PLAYER_CPU|PLAYER_HUMAN` and sets `sPuppetMask`;
  (b) make the host's own State broadcaster skip it (it drives the real kart now);
  (c) leave the mid-race handoff / filler-adopt / `MidRaceAdmitted && LastStateMs==0`
  continuity logic intact so a mid-race joiner still works. That web of
  occupancy/adopt state is only provably correct by running it, which I cannot do.
- **Default-off keeps ship-risk at zero.** All of it sits behind `gNetClientServer`;
  with the cvar off the shipped two-way puppet path is byte-for-byte the current
  behaviour. So building it cannot regress the default experience — but that also
  means *only the rig can tell us if it works at all.*

**Why it is on hold, deliberately:** this Phase 0 gate exists precisely to "prove
input reaches the host, in order, right slot, *before Phases 1+ depend on it*."
Building the delicate host-owns-physics rewrite on a transport path that has not
been seen working on the actual LAN is the same build-on-an-assumption move that
caused the whole FOV detour. Phase 0 is committed and green; the rig check above is
two minutes and decides whether the next ~200 lines are wasted or sound.

## Phase 1 — landed (builds + selfcheck green), awaiting rig validation

Owner chose to build it now behind the **off-by-default** `gNetClientServer`
(checkbox: Settings ▸ Netplay Client-Server). With the flag off every touched path is
byte-for-byte the shipping puppet behaviour. What it does while **on and hosting**:

- [`NetApplyRemotePads()`](../src/engine/network/NetPuppet.cpp), called at the tail of
  [`read_controllers()`](../src/main.c): for each occupied guest slot with live
  input, flip its `gPlayers[pid]` to `PLAYER_HUMAN` (clear CPU + puppet bit) and write
  that slot's `LatestInput` onto `gControllers[pid]` — held fields replay every frame,
  edge fields (`buttonPressed`/`Depressed`, `stickPressed`) fire only on a new `seq`.
  This is the staff-ghost mechanism verbatim ([`replays.c`](../src/replays.c) drives a
  `PLAYER_HUMAN` kart by writing `gControllerEight` each frame), so it rides a path the
  engine already proves works. Placed after `update_controller(0..3)` so a guest on a
  physical pad index survives the frame; indices 4-7 are never refreshed by the engine.
- [`UpdatePuppets`](../src/engine/network/NetPuppet.cpp) skips a guest row on a
  client-server host (`csGuestRow`), so the puppet layer neither strips `PLAYER_CPU`
  (which would make the HUMAN flip miss) nor mirrors the guest's State over the host's
  authoritative sim. The guest's State still arrives and drives the Phase 0 `[NetInput]`
  log but is otherwise inert on the host.
- `HandLostKartToAI` already restores `PLAYER_CPU` when the driver's socket dies, so a
  dropped guest falls back to a host AI kart unchanged.

**Known ceiling / not yet done (honest):** (1) guests still run their OWN physics and
render their own kart from their local sim — divergence between the two screens is
*expected* until Phase 2 makes the client render the host's authoritative position;
Phase 1 only makes the HOST authoritative. (2) A guest kart on `gControllers[4]`
(host + 4 guests, 5-player) overwrites the debug aggregate pad `gControllerFive`; it
steers nothing in a race, so this is cosmetic-to-debug only, noted not fixed. (3)
Camera-relative steering: a non-zero `PLAYER_HUMAN` steers off its own heading like
splitscreen, which is correct, but netplay forces 1P camera mode — if the second human's
physics secretly needs a real per-player camera, that shows up here first on the rig.

**Rig test for Phase 1:** both on same build, host enables the checkbox, start a 2P
race. The guest's kart on the HOST's screen should now follow the guest's inputs with
full collision/AI physics (the host "drives" it), while the guest's own screen still
simulates locally — expect the two screens to drift apart; that drift is Phase 2's job.
If the guest kart ignores input entirely on the host, the pad→pid mapping or the
`PLAYER_HUMAN` flip is wrong and that is the first thing to instrument.

### Phase 1 rig result (first owner test)

Owner ran a 2-machine test with the flag on and saw the same divergence as before:
the two screens disagreed on who was in front, and a triple-shell count differed
(host 0 / client 1). This is expected, not a Phase 1 failure. Phase 1 made the HOST
authoritative but left the guest running its own local physics and resolving its own
items, so there are still two independent simulations of the same karts. Position
disagreement is Phase 2's target (the guest renders from the host's State instead of
its own sim); the item-count split is Phase 3's target (the host owns pickup/use/hit).
On LAN, where both machines run identical physics from near-identical input, Phase 1
alone is deliberately near-imperceptible; its payoff is only visible once the second
simulation is switched off.

### FOV "Widen View For Nearby Rivals" removed

Removed outright (function `NetPuppetFovBoost`, its `camera.c` addend write, the
`race_logic.h` declaration, the PortMenu checkbox, and the now-orphaned
`D_80164678` extern). It fired only for karts in `sPuppetMask`, and Phase 1 clears
that bit for guest karts - so the feature and the client-server model are structurally
incompatible (the widen existed to hide the puppet rendering we are retiring). It was
a default-off cvar, so this is dead-code deletion; `camera.c` is back to its stock FOV
handling.

## Phase 2 + self-kart smoothing — landed (builds + selfcheck green), awaiting rig

Owner chose the playable-in-one-step route: position authority AND a minimal
prediction shim together, so the change never rubber-bands. Protocol v17.

**Mode declaration, not inference.** `StartPayload.clientServer` (v17) freezes the
host's `gNetClientServer` choice into the race-arming packet; mid-race joiners get it
replayed too (the takeover path builds a fresh `StartPayload`, and omitting the flag
there would tell a joiner "puppet mode" inside an authoritative race - caught
pre-ship). Clients adopt the host's stamp and the local cvar is irrelevant afterwards.
EVERY host-side decision (puppet skip, pad apply, broadcast scope) reads the frozen
`NetSession::ClientServerRace()`, never the live cvar, so flipping the checkbox
mid-race cannot desync the host from the guests it already briefed.

**Wire policy** ([`NetSession.cpp`](../src/engine/network/NetSession.cpp)): the host
drops inbound guest State outright in a CS race (those poses are produced there, and
relaying a guest's stale view would spread it as gospel). A CS guest skips its own
State emit but deliberately keeps `mSentRealState` false so it goes on accepting host
poses for its own slot. Own-slot packets now land in `mRemote[localSlot]` for a CS
client. The pad send was MOVED ABOVE the State emit in `Tick`: that emit bails out of
`Tick` early in two places, and ordering the pad stream first guarantees a guest's
input - the host's only source for its karts - can never be starved by an emit-time
bail. My first version used an early return there and silently killed the input feed;
review caught it.

**Host broadcast** (filler seam in [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp)):
in a CS race the host broadcasts its ENTIRE field through the seam the AI filler
already used (the occupancy skip simply is not applied), so every puppet - and each
guest's OWN kart, tagged with that guest's slot - comes from the host's sim. A guest
receives its own kart as a normal own-slot State packet: the same store/consume seam
the mid-race-join stand-in already used.

**Self-kart smoothing** (`ReconcileSelfKart`, run after the engine's sim): the client
still runs FULL local physics every frame (stick never lags, collisions stay
local-feeling); the host's pose is only a slow leash - dead-zone 120 units (do
nothing), then 6% follow per frame (a drift closes over roughly a second), 4000+
snaps (teleport/respawn). The host pose is led by our own last-frame movement before
comparing, so the leash does not fight our velocity. Rotation is untouched: the owner
steers and identical physics means headings agree. Skipped while `mPendingHandoff`
owns the kart during a mid-race join.

**What the rig should now show:** both screens draw every kart from ONE simulation
(the host's) except each player's own kart, which is local prediction gently corrected
- so the front-runner disagreement should collapse to a small, transient along-track
offset rather than two karts occupying different halves of the track. Item counts
still diverge: that is Phase 3. Known limits: the dead-zone/alpha/snap constants are
first guesses (a tug-of-war if input latency grows, a visible nudge if drift goes
gross); thunder/boo/hit resolution stays per-machine until Phase 3; the GP path
re-declares the mode only at lobby, not between GP races.

## Phase 3a — item presses stop getting lost in sampling (root cause of the shell split)

Tracing the reported "host had no shells, client had one" produced a **root cause that
is not item authority at all**: netplay pins `gTickLogic` to 1 (a 60 Hz sim, so puppet
motion is smooth) while Input ships on the ~30 Hz State cadence, and the provider read
`pad.buttonPressed` *instantaneously* at send time. Item use is edge-only
([`check_player_use_item`](../src/racing/actors_extended.c:984) tests
`buttonPressed & Z_TRIG`, then CLEARS it), so any press that began and ended between two
sends never reached the host - the host legitimately fired fewer items than the player
saw, at roughly a 50% miss rate.

Fix at the sampler: [`InputEdgeLatch`](../src/engine/network/NetProtocol.h) ORs
press/release/stick edges across every engine frame and the Input provider drains it,
so a packet carries every edge since the last one. `NetRecordLocalEdges()` is called
from `read_controllers()` *before* `NetApplyRemotePads()` and before the sim consumes
anything (the clear-on-fire behaviour means a later read is already too late). Drained
in `OnRaceStart` so menu navigation can't deliver a stale Z as an item use at the green
light. Self-check pins accumulate / drain-once / channel-separation.

Known ceiling (marked in code): two presses of the SAME button inside one ~33 ms window
collapse to one, so a double-tap can still under-fire. Upgrading means a per-press queue
in a variable-length packet - more than the game's own item-use cooldown needs.

Also latent, NOT fixed: `check_player_use_item` loops only `gControllers[0..3]`, so a
guest mapped to playerId >= 4 (5-player CS race) could never use items. Widening that
loop would change staff-ghost behaviour (pid 7 is `PLAYER_HUMAN` too), so it needs its
own change and a rig, not a blind edit.

## Phase 3b — NOT built blind, and why (decision, awaiting rig)

Full item authority (host owns pickup/use/hit, guests render replicas only) is the plan's
Phase 3, but tracing showed it is **not independent of the Phase 2 shim**: both screens
now run their own item logic for the *same* kart, and the client's own kart was never a
puppet, so both machines emit item events for it. Silencing the guest's emitters (the
obvious move, mirroring Phase 2's State policy) would delete the guest's own
shells/bananas/boo/thunder **visually**, because the host's replica actors never spawn on
the guest for its own kart - it is not in `sPuppetMask`, so `ApplyRemoteItems` skips it.
That would trade a count mismatch for missing items on screen: strictly worse to look
at, and unverifiable without the rig.

Correct sequencing, once Phase 2 has been validated on the LAN rig:
1. make the guest's OWN kart consume host item events as a replica (an explicit
   own-slot CS check, not the puppet mask - that mask is the immunity gate for local
   actors, see `NetIsPuppetPlayer` call sites in `actors.c`/`race_logic.c`);
2. then silence the guest's item emitters and route pickup grants host-side.
Both steps hinge on how the reconcile shim behaves in practice, which is exactly what
the pending rig pass measures. Building them on unvalidated position authority is the
same bet that cost the FOV detour.

## Second rig run — one false assumption, two visible bugs (both fixed)

Symptoms: a leading guest "suddenly stopped", and the guest "crashed the same way" as
the host's kart after a bomb. Same root cause in both: **vanilla reads `PLAYER_HUMAN`
as "a human sitting at THIS machine"**, and Phase 1 marks guest karts `PLAYER_HUMAN`
purely so the networked pad drives their physics. Puppets never tripped these paths
because that layer strips `PLAYER_HUMAN`/`PLAYER_CPU`; the flip put guest karts back in
front of them. Added [`NetHostGuestKart(pid)`](../src/engine/network/NetPuppet.cpp)
(role Host + CS race + still flagged HUMAN, so a driver whose `PLAYER_CPU` was restored
on disconnect drops out automatically) and excluded those karts:

- [`func_8028EF28`](../src/racing/race_logic.c:493) - the human-finisher cascade. A
  `PLAYER_HUMAN` completing lap 3 gets `PLAYER_CINEMATIC_MODE` (and
  `update_race_position_data` skips cinematic karts, so it visibly **stops**), plus in a
  2/3/4-player field `gRaceState = RACE_FINISHED` and a forced `SPINOUT_TRIGGER` on the
  runner-up. That single branch explains "stopped" AND "crashed identically". Gating it
  restores puppet-mode behaviour exactly: the kart falls through to the CPU lap-3 branch
  (same `func_8028EEF0` park, no race-end cascade).
- [`OBombKart::FindTarget`](../src/engine/objects/BombKart.cpp:518) - "ensure it doesn't
  go after AI karts" is implemented as `type & PLAYER_HUMAN`, so the Double Deck bomb
  began hunting guest karts it used to ignore; its blast gives `VERTICAL_TUMBLE_TRIGGER`
  to anything within 25 units. Excluded for CS guest karts.
- [`func_8028F970`](../src/racing/race_logic.c:763) - found by auditing the same class,
  not from a report. The hot-seat loop gives every `PLAYER_HUMAN` L_TRIG (cycle that
  player's camera + zero his controller) and START (pause, with THAT controller index).
  A guest's pad is fed from the network, so a guest pressing START would pause the
  HOST's race (the existing `!NetIsGuestClient()` guard only covers this machine being a
  guest, not a guest kart on a host). Skipped.

Audit of the remaining `PLAYER_HUMAN` sites (conclusion, not a change): the ~50 in
`player_controller.c` are the physics/feedback path guest karts are SUPPOSED to run -
the staff ghost (`PLAYER_HUMAN` + `gControllerEight`) proves that whole path tolerates a
screen-less "human". `check_player_use_item` wants HUMAN (guests must use items; its
`i < 4` loop bound is the separate pid>=4 gap noted above). `code_80005FD0.c`'s render-
distance, vehicle-collision and CPU-aim-on-highest-human checks become *more* correct
with a guest as a real competitor. `func_802903D8`'s `oneLocal/twoLocal` puppet gating
is right under CS unchanged (the host now legitimately owns both karts in contact
resolution; a client's own kart was never a puppet). Unaudited low-risk residue:
`code_80005FD0.c:655` per-player render flags, and `D_80163330[i] = 3` seeded for humans
at init if a joiner's kart is already flipped - neither is a known symptom path.

**Practice note:** `PLAYER_HUMAN` is now an overloaded flag. Any future code that means
"the local player" must test `!NetHostGuestKart(i)` too (or `NetLocalDrivesPlayer`).
Both bugs here were found by grepping the flag, which is the cheap way to catch the
third one.

## Third rig run — the Phase 2 self-kart "leash" was a design error: REMOVED

Report: on the CLIENT only, "the client just gets stuck after a while and receives
random damage". Diagnosis by elimination: **Phase 2 changed exactly one behavior on a
client - the leash.** Everything else added was host-side (`NetApplyRemotePads`, the
filler broadcast, `HandleState` dropping guest State) or send-side (skipping our own
State emit). The client's own kart was untouched by the rest of Phase 2.

Why it fails, and why it was not a tuning mistake. The comment claimed both machines
run byte-identical physics from LAN input so only along-track drift appears. False:
item boxes roll from **each machine's own RNG**, so from the first box the two worlds
have different items in hand, therefore different hits, therefore different positions.
Divergence is not a small drift to be absorbed by a dead-zone; it is unbounded and
grows the longer a race runs - exactly matching "after a while". Once past
`kSelfDeadZone` the code moved a **fully locally-simulated** kart toward a pose from a
different world: the client's own collision/terrain code then held it (walls, water,
off-track = "stuck") and its own hazards were still live against it ("random damage").

The general lesson, worth keeping: **a kart is either simulated locally or it is a
puppet of the host. A half-puppet - local physics plus external position correction -
is the one combination guaranteed to fight the local world**, because every force the
local sim applies (collision, terrain, hazard hits) is computed for a pose the leash is
simultaneously overriding. Puppets work precisely because they are inert: no physics,
so nothing to disagree with. So the two legitimate end-states are
(a) local authority + no correction (classic netplay; screens drift), or
(b) full host authority: the client's own kart becomes a puppet too (immune, renders
from the wire) and the stick is forwarded as input - which is real client-side
prediction (Phase 4), needing rollback or the player feels latency on every bump.
Chosen interim: (a). The leash is deleted outright along with its state
(`mSelfPos`, `mHasSelfTarget`, the two reset sites, the header declaration), not
disabled by a cvar. `UpdatePuppets` still skips the own slot, so a CS client's own kart
is simply never touched from outside.

Verified safe to remove: the camera resolves its kart by PLAYER INDEX
([`camera.c:347`](../src/camera.c:347) `CM_GetPlayerCamera(player - gPlayerOne)`; the
freecam re-points `gScreenOneCtx->player = &gPlayers[idx]`), not by `PLAYER_HUMAN`, so
nothing about the local view depended on the leash. Own-slot State is still stored
because `ApplyPendingHandoff` consumes it to place a mid-race joiner on the host's live
pose - a comment in `HandleState` claimed it was stored "for ReconcileSelfKart" and was
corrected rather than left to lie.

**Configuration, settled from the code:** there is exactly ONE functional read of
`gNetClientServer` - [`NetClientServerHostActive()`](../src/engine/network/NetPuppet.cpp)
- and it returns 0 unless `role == Host`. The client's checkbox is a no-op by design
(the client adopts the host's `StartPayload.clientServer`). Tooltip rewritten to say so,
because "enable it on both" is the natural wrong guess and cost a test cycle.

**Process note (second offence).** For this bug I first blamed a plausible-sounding
cause (the bomb-cart's `PLAYER_HUMAN` targeting) that was real but was NOT the reported
symptom, and shipped a fix for the wrong thing. Both of the run-2 symptoms did come from
that same code path, so that fix stands - but the client symptom was mine from the
start. The cheaper order, which I used only after being told to "check the code again":
enumerate what the suspect change actually alters per role (here: one client-side
behavior), before theorising about engine quirks.

## Phase 2b — FULL host authority: one simulation per kart (built; rig pending)

Run 4 ("not buggy, unplayable": a guest kart vanished from the host, then total desync)
named the design flaw the earlier patches kept circling: the hybrid ran the host's
simulation of a guest kart AND the guest's own local simulation - two authoritative
copies of one racer, split apart by the first local disagreement. Puppetizing the guest
kart host-side (Phase 1) was half a mode; the leash was the other half done badly.

**Rule of this mode, now complete:** on a client-server race, exactly ONE machine -
the host - simulates EVERY kart in the field, including every guest's own kart. Guests
forward their pad (Phase 0/1 machinery, unchanged) and draw EVERYTHING they see,
themselves included, from host snapshots. There is no second world to disagree with,
so desync is structurally impossible - that is the whole point, and it is why item
outcomes (each machine's own box RNG) stop mattering.

**Client side (`NetPuppet::UpdatePuppets`).** The own slot is no longer skipped: it goes
through the identical puppet path - strip `PLAYER_HUMAN`/`PLAYER_CPU`, consume the
host's State tagged with OUR slot (the wire path already existed: the host's filler
provider broadcasts the whole field rank-stamped, and `HandleState` stores own-slot
packets on a CS client), interpolate, mirror effect bits. Two deliberate local
exceptions:
- **lap counting stays local.** `gLapCountByPlayerId[0]` advances from the interpolated
  position crossing the line (`update_player` runs for every kart). Overwriting
  `lapCount` from the wire would let the two sources fight (mirror usually wins because
  our interpolated kart LAGS the host's) and the client's own finish could never fire.
- **the finish cascade treats the own kart as "the human that finished".** Vanilla's
  human branch in `func_8028EF28` is what ENDS a VS race; a stripped puppet cannot match
  `PLAYER_HUMAN`, so the condition ORs in the new `NetCsClientOwnKart(0)` (role+flag
  only, not puppet-mask - before the first tick the kart is still HUMAN anyway). This
  is the exact mirror of `NetHostGuestKart` from run 2: that helper EXCLUDES a host's
  guest karts from human machinery, this one INCLUDES the client's own kart in the
  machinery that ends its race. Both comments point at each other.

**HUD item window.** A puppet never touches a local box, so the window state machine
never advances. The per-snapshot mirror (`mSlotKnownItem`) already knows the host's
roll; on a change for OUR slot it calls `func_8007ABFC(0, item)` (re-init with override
- the same seam the mid-race handoff re-grant uses) or `ClearLocalItem` on the
item->empty edge. `BooSteal` needed its own hook there because its bookkeeping rewrites
`mSlotKnownItem[localSlot]` locally, which would otherwise make the host's next
snapshot read as "unchanged".

**What a puppet already gives us for free** (verified, not assumed):
`evaluate_collision_for_players_and_actors` exempts `NetIsPuppetPlayer` - so no local
box pickup and no local hazard hits for our own puppet (run 3's "stuck + random damage"
becomes impossible); `SyncItems`/`NetBroadcastThunder` gate on `NetLocalDrivesPlayer`,
so item traffic for our kart flows from the host only; `ApplyRemoteItems` filters
echoes by `NetLocalDrivesPlayer`/emitter-slot, which stays correct now the host emits
for our slot (a proposed owner-predicate "fix" for Consume was checked at the emit site
and REVERTED - `targetSlot` is always the emitter's slot, so the original filter was
already right, and the change would have cut death animations short in classic mode).
Camera and HUD bind by INDEX (skybox_and_splitscreen.c:738, camera.c:347), verified.

**Expected feel (owner-approved trade-off):** the guest's own kart reacts about one
snapshot (~33 ms, `kStateIntervalMs`) late - the pad goes up, the host moves the kart,
the pose comes back. Interpolation + dead reckoning hide the cadence but not the
latency. On a wired LAN this is what "driving a network kart" feels like, and now BOTH
screens agree on every collision and item. Known cosmetic residue: drift smoke and a
few particle effects gate on `PLAYER_HUMAN` and will be missing for the own kart; no
name tag over it (guarded).

## Run 5/6 post-mortem: the authoritative host never DISPATCHED input (root cause)

Symptom across runs: the guest's own kart would not move. The new per-instance logs
answered it in one pass instead of another theory:

    host:  [NetInput] slot=1 seq=199 stick=(0,0) btn=0xC000 ...   <- 201 packets, no gaps
           distinct stick values: (84,0) x9, (-84,0) x7           <- stick DOES arrive
    host:  [NetDiag] p1 type=E010 -> C010, speed=0.0, pos unchanged

Reading that type word with the real flags (EXISTS 0x8000, HUMAN 0x4000, CPU 0x1000,
START_SEQUENCE 0x2000, plus a constant mystery bit 0x10): E010 = EXISTS|HUMAN|
START_SEQUENCE and C010 = EXISTS|HUMAN - the only difference is the start-sequence
bit dropping when the flag fell. Both samples are already HUMAN without CPU, i.e.
`NetApplyRemotePads` had claimed the kart BEFORE the first sample, and it sat in
exactly the state `handle_a_press_for_player_during_race` accepts (`HUMAN && !CPU`)
yet never moved. That rules out the flag flip and the wire, and localises the fault
to input DISPATCH:
`handle_a_press_for_all_players_during_race()` (player_controller.c): under
`SCREEN_MODE_1P` + `GRAND_PRIX/VERSUS` it calls the per-player handler for **gPlayerOne
only**. That function (`handle_a_press_for_player_during_race`, gated on
`PLAYER_HUMAN && !PLAYER_CPU`) is the ONLY path that turns pad bytes into
steering/acceleration (`func_80037CFC` -> `func_80033AE0`). Vanilla can get away with it
because in 1P screen mode exactly one player is ever human; netplay's 1P+VS grid breaks
that assumption. The fix is one loop handing pids 1..7 to the same handler - the inner
gate still decides, so offline and every puppet case select nothing.

**Why classic netplay "kinda worked"** and CS mode never did, in one sentence: in
classic each machine's own kart is always pid 0 - the single player vanilla's 1P dispatch
covers - so its guest karts were puppets (pose-only, no input needed), while CS mode is
the first mode where a *nonzero* pid must be driven locally.

**Known ceiling, same shape, not yet hit:** `check_player_use_item()` iterates only
`gControllers[0..3]`, so a guest occupying pid 4..7 would steer but never use items.
LAN rigs are 2-4 players; if that ever matters, widen that loop the same way.

## Run 7: the guest kart moved but "stiff as a board" (v18 lean mirror)

Control worked; the guest's kart just never leaned, never showed its side in a turn
and never looked like it was sliding. Cause: every one of those looks comes from ONE
field, `player->unk_0C0` - the angle between where the kart points and where it is
actually travelling (vanilla computes it in `func_8002AE38` as
`atan2(velocity) - atan2(heading)`, clamped to +/-0x1C70). The renderer reads it for
body rotation (`render_player.c:1208` `spC0 = -rotation[1] - unk_0C0`) and for the
lean animation frames (`:1207`, `:1280`, `:1342`). A puppet runs no movement
integrator, so that field was never written on the machine drawing the kart - every
remote kart in the history of this project has been drawn dead ahead. It only became
noticeable now that a puppet is the kart you are looking at.

Fix (protocol v18, two bytes): the simulating machine puts its `unk_0C0` in the State
packet; the puppet lerps it with the same `kFollowAlpha` as yaw. Mirroring beat
recomputing it locally, because vanilla's own writer derives it from `velocity` and
the steering accumulators, and on a puppet both are ~0 - a local recompute would
actively pull every remote kart back to straight. Side effect worth knowing: classic
netplay's remote karts lean correctly now too.

Side effect, and a good one: the skid-noise selector keys on `|unk_0C0| > 3500` OR
`DRIFTING_EFFECT` (`audio/external.c:2252`) and the tyre-noise mix reads `unk_0C0`
directly (`:1977`), so mirroring the angle also gives a remote kart its sliding SOUND
on every peer - driven by the host's real lean, not a guess.

## Run 8: drift visuals + drift smoke + the 4-pad item limit

Three things that all came down to "the netcode layer never looked at data it
already had, or a vanilla loop assumed four players".

1. **Drift look.** `StatePayload.flags` bit 0 has carried the owner's
   `DRIFTING_EFFECT` since v2 and nothing on the receive side ever read it, so no
   remote kart ever drifted visually. Now mirrored into `pl->effects` in the
   snapshot apply (mask it in the merge so it can also END). Safe: the two places
   that would fight the bit - `func_80036C5C` (sets it from R/Z) and `func_80036CB4`
   (clears it for non-HUMAN karts) - are both inside the movement path a puppet
   skips. This is also why the bit never got cleared by itself and needs the mask.
2. **Drift smoke.** The particle gate tested `DRIFTING_EFFECT && PLAYER_HUMAN`; a
   puppet is intentionally neither flag. Gate relaxed to accept a puppet
   (`NetIsPuppetPlayer`) as well, so the effect bit alone is the authority for a
   remote kart. No PLAYER_HUMAN was faked anywhere.
3. **Items for a guest on pid 4..7.** `check_player_use_item()` looped
   `gControllers[0..3]` (vanilla: never more than four HUMAN karts). The host drives
   every guest kart, so with 5+ karts a guest's Z press was written to pad 4..7 by
   `NetApplyRemotePads` and never read - steer and accelerate fine, item never
   fires. Loop now runs to `NUM_PLAYERS` (verified `gControllers[NUM_PLAYERS]` at
   `main.c:64`, and `player++` in lockstep is valid because `gPlayerOne..Eight` are
   `&gPlayers[0..7]`). The `PLAYER_HUMAN` test inside still rejects every CPU kart,
   so offline behaviour is unchanged. NOTE: this ceiling only bit pids 4+, so it is
   NOT the explanation if items failed in a 2-player test - that needs a log.

## Run 9: "drift smoke made steering worse" - a half-mirror is worse than none

Mirroring the drift bit alone REGRESSED the feel, and the reason is worth keeping.
The camera's drift branch (`camera.c:855`, duplicated at `:977`, plus `:789` for
plain turns) swings the view from `player->unk_078` and NOTHING else. Giving a puppet
`DRIFTING_EFFECT` without that field put it on that branch's `unk_078 == 0` path,
which parks `camera->unk_B0` and drops the tracking limit to 100 - a locked, laggy
camera that feels exactly like "when I drift with the new smoke, I cannot steer".
The rule for every future mirror: **mirror the field the consumer reads, not the
flag that selects the consumer.** So v19 carries `unk_078` (`StatePayload.steer`) and
copies it straight onto the puppet, unsmoothed - the camera already eases via
`move_s16_towards`. Safe: every reader of `unk_078` outside the movement path is a
camera function, and the movement path is precisely what a puppet skips.

"Jumping not high enough" was not a missing hop. The drift hop is `kart_hop()` ->
`kartHopVelocity` -> added to `pos[1]` inside the movement path, so the client
receives its RESULT as the host's `pos[1]`; the client was flattening it. The
horizontal follow constant (0.25, chosen for smooth position tracking) closes only a
quarter of the gap per frame and a hop is a ~10 frame arc. Vertical now follows at
0.8 (`kFollowAlphaY`): height cannot overshoot into anything, so tracking it hard is
free and needed no new wire field.

"No bumping sound": the drift/bump audio selector keys on `DRIFTING_EFFECT`
(`audio/external.c:1982`, `:2284`) and the tyre mix on `|unk_0C0|` (`:2252`, `:1977`),
so mirroring those turns the sliding SOUND on for everyone. The one-shot hop chirp
(`func_800C9060(arg2, 0x19008000)`, `player_controller.c:4297`) is still NOT
reproduced: it plays inside the human input path a client skips, so it needs a
per-event audio hook rather than a state mirror. Raise it only if it still stands out.

## Run 11: CS controls "awful" on LOOPBACK - the follow filter, not the wire (fixed, tunable)

Owner ran `cs_pair.bat` (one PC, so the "wire" is 127.0.0.1): *"works super sync, but
the controls of the client are awful. delayed, no jumping, stuck into the ground,
drifting delayed, cart animation delayed."* The sync verdict and the feel verdict
together are the diagnosis: on loopback the pad->host->pose round trip is ~2 snapshot
intervals (~32 ms), so NOTHING on the wire explains a feel measured in quarters of a
second. The only other delay in the path is ours: the CS client's own kart is puppeted
through the same `kFollowAlpha = 0.25` chase as remote karts, which closes only 90 % of
one snapshot's step after **8 frames (~265 ms at 30 fps)**. A loose chase also
FLATTENS the hop arc (the snapshot's airborne `pos[1]` is gone before the follow
closes - "no jumping"), lags the ground line ("stuck into the ground"), and lags yaw +
lean ("drifting/cart animation delayed"). All five complaints, one constant.

Fix: the CS client's OWN puppet kart follows position, yaw and lean at
`gNetOwnFollowAlphaPercent` (default 60 %, ~84 ms to 90 %). Scope is provably narrow -
`followAlpha` differs from `kFollowAlpha` only under `slot == localSlot &&
puppetOwnSlot`, which is false for every remote kart, false in classic mode
(`ClientServerRace()` false), and false during a handoff. Remote karts and classic are
untouched by construction, answering the owner's "don't delete classic mode": both
modes ship, both keep their previous behaviour except this one row.

Why tightening is SAFE here when the deleted leash was not (the run-3 scar tissue):
the leash applied external correction on TOP of live local physics, so local
collision/terrain forces fought it. A CS own-kart resolves NO collision on this
machine (`func_802903D8` returns early when neither kart is local; own-kart is always
puppet-flagged) and is exempt from box/hazard hits, so there is no local world to
fight - a puppet can track hard precisely because it is inert. This is the same
"one sim per kart" architecture paying rent: it also makes its own client feel fixable
without prediction.

Not Phase 4: no prediction, no rollback, no input buffer. Phase 4 remains the step
that removes the ~32 ms round trip itself (pad press moves the kart immediately and
reconciles later). This constant only removes the 265 ms of self-inflicted smoothing.
If the feel is still not native at 60-100 %, the remaining floor IS the round trip and
Phase 4 is the only remaining lever. Exposed as
Developer > "Client-Server Own Kart Follow" (25-100, default 60) so the whole ladder
can be A/B'd live without a rebuild; at 100 it snaps to each snapshot, which reads as
a hard floor test - if even 100 feels delayed, the delay is the wire, not the filter.

### Run 11 RESULT: the follow constant was NOT the cause. Full host authority cannot
### feel like Mario Kart, and that is now measured rather than predicted.

Owner swept the slider 25 -> 100 as the CS client: *"almost all settings were bad, 100
was like the least worst, but still bad. it just doesn't feel like mario kart anymore."*

100 % is the null hypothesis made playable: the own kart snaps to the host's snapshot
the frame it lands, so THIS layer contributes no smoothing at all. It still feels
wrong. Therefore the feel loss is not the filter, and no further tuning of it, nor a
time-based alpha, nor better dead reckoning, will recover it. The plan's Run 10
conclusion is confirmed by experiment rather than reasoning:

  "Every fix in runs 8-10 has been the same fix: vanilla computes a movement-path
   value locally and a puppet has to be fed it over the wire ... it is open-ended."

What "feels like Mario Kart" actually is, mechanically: the local movement integrator
(`func_80028864` dispatch, drift charge -> mini-turbo, `kart_hop`, the slide-angle
economy in `player_controller.c`) plus a camera coupled to THAT sim by index. A
client-server client runs none of it for its own kart - the kart is stripped of
PLAYER_HUMAN/PLAYER_CPU, resolves no collision, and receives ~8 mirrored fields per
snapshot. The residual is not ~32 ms of wire; it is the absence of the thing that
produces the feel, approximated after the fact by a pose stream. The camera compounds
it: it smooths a target that itself arrives in 16 ms quantised, extrapolated steps.

Consequences, stated as decisions rather than vibes:

1. Making the CS client feel native requires it to run its own kart's real local
   physics immediately and be corrected when it disagrees - i.e. Phase 4 proper
   (prediction + reconciliation, and for honesty: rollback or accepted snap-backs).
   The naive version of exactly that is the leash, deleted in run 3, and it failed for
   a reason worth keeping: correction applied on top of live local physics fights every
   local force (walls, water, hazards). Phase 4 is therefore a genuinely different
   mechanism (reconcile against an input-delay tick buffer, Phase 5), not a retry.
2. Classic mode's own-kart feel needs NO work - that is already what it does, which is
   why the owner's complaint has never been about classic feel.
3. What classic mode still lacks is the collision geometry (measured in
   netcode-architecture.md 3c: puppet pose error 7-9 units against a 6.0-unit contact
   distance, so the two screens' bump verdicts differ roughly half the time). That is a
   SEPARATE defect from feel, it is measurable, and it has cheap candidate fixes that
   do not require Phase 4 - notably widening the netplay contact band by the measured
   pose error rather than moving any pose (widening decides when a bump counts; it
   creates no local/world disagreement, so it does not reopen the run-3 failure).

### Run 11b: measured pose error by follow constant - the follow filter IS the pose
### error, and Phase 4 is probably the wrong next spend

Same method as netcode-architecture.md 3c (pair the same character's position on its
OWNER's machine against the other machine's copy at matched wall clock), run on the
00:44-00:48 client-server sweep instead of a classic run:

    Luigi on the CLIENT, own kart, slider at 100 %  -> median 1.0 units   (~33 ms)
    Mario on the CLIENT, remote kart, alpha 0.25    -> median 5.1 units   (~101 ms)
    (classic run, both karts at alpha 0.25          -> median 6.3-6.4 units)
    kart contact threshold for reference            -> 6.0 units

The pattern is unambiguous: **whatever runs at `kFollowAlpha = 0.25` carries ~5-7 units
of pose error; whatever snaps at 1.0 carries ~1 unit.** The network contributes ~1
unit; our smoothing contributes the other 4-6. Two consequences, and one of them
reverses a recommendation I made earlier in this same session:

1. Phase 4 (prediction + rollback) exists to remove round-trip latency. But the CS
   client's own kart is ALREADY within ~1 unit / ~33 ms of the host's authoritative
   position at slider 100 % - near the floor this pipeline can reach - and the owner's
   verdict at that setting is still "doesn't feel like Mario Kart". So the 33 ms is not
   what the feel is missing, and a rollback engine bought to recover it will most
   likely not deliver the feel. My earlier framing in this session ("if it still feels
   delayed at 100 %, the residual is the round trip and Phase 4 is the only lever") was
   wrong in its implication: the residual is real but small, and not the cause.
2. What the CS client is actually missing is the local movement integrator and a camera
   coupled to it - which is exactly what CLASSIC mode already has for its own kart
   (0 ms, native feel). So the target combination is classic's feel PLUS a tighter
   remote pose, and the measured table says the remote pose is improvable by 4-6 units
   with one constant, no packets, no protocol change, no rollback.

## Run 12 (SUPERSEDED by Run 13, see its RETRACTED note below): "bumps and close passing
## look wrong" - the side-by-side branch is a teleport, not a push

The owner's narrowing answer to a question I should have asked many runs ago: *"My own
kart is fine; only bumps and close passing look wrong."* That kills every
input-latency and own-kart-authority theory in one sentence, and it redirected the
search from "where is the pose" to "what does contact DO".

### Root cause: a wheel-to-wheel fight lands in the hard-reposition branch

[`func_802903D8`](../src/racing/race_logic.c:1139) splits the contact response on
RELATIVE speed at [`:1267`](../src/racing/race_logic.c:1267):

- `|velTwo - velOne| >= 0.2` -> impulse: `velocity += signed push`, physical.
- `|velTwo - velOne| <  0.2` -> [`:1272`](../src/racing/race_logic.c:1272): writes
  `pos` outright, snapping each kart to `(box1+box2)*0.55` from the other's rendered
  pose. An instant teleport.

The bug is which case takes the second branch. Two karts racing **abreast** have
near-zero relative velocity by definition - that IS what "side by side" means. So the
entire head-to-head case, the thing the owner says feels wrong, is routed to the
teleport, and the impulse branch is only ever reached by a rear-end or head-on hit.
Offline that teleport is invisible because both positions are truth. Under netplay the
"other kart's pose" it reads is a puppet 5-7 units from the truth (3c's measurement),
so it teleports the local kart to a position derived from a pose the owner vacated,
applies it on ONE machine only, and the next snapshot pulls the pair back. Sideways pop
then snap back - the reported symptom, precisely.

This also explains the run-11b slider result honestly, and corrects my own framing: I
called the follow constant "the cheap experiment worth trying" for bump disagreement.
The slider only changes this branch's **input**, never its **shape** - with a perfect
pose the branch is still a teleport applied on one machine. Hence "25% feels almost
like 100% ... both have the same problems". No follow value could have fixed it, so the
owner's null result was guaranteed by the code, not by luck.

### Fix: separate by velocity, netplay pairs only, in that one branch

Under netplay the low-relative-speed branch now pushes
(`velocity += normal * (-sp74 * scale)`, cap 0.8/frame) instead of writing `pos`. It
reuses the mechanism the sibling impulse branch already uses [`:1288`](../src/racing/race_logic.c:1288),
and preserves the invariant that makes the whole function correct: **no machine ever
writes a puppet's position** (that is what used to shove puppets through the
rear-camera cull - "I can't see him"). Vanilla's teleport stays for offline.

Three mechanisms verified rather than assumed, because the fix dies if any is wrong:

1. **The impulse survives.** `velocity` is persistent state, not derived per frame:
   [`player_controller.c:1931`](../src/player_controller.c:1931) copies it to a local,
   adds friction-damped steering toward a target, writes back at `:2124`, and position
   integrates from it at `:1982`. So the push decays smoothly instead of being
   overwritten next frame. Had velocity been recomputed from heading+speed, this entire
   approach would have been silently inert.
2. **The sign cannot invert.** [`:1209`](../src/racing/race_logic.c:1209) returns when
   `sp74 > 0`, so inside the branch `sp74 <= 0` and `-sp74` is the penetration depth.
   Same convention as the pre-existing `-sp74 * 0.5f` positional correction.
3. **It self-limits.** Push is proportional to penetration, so it is exactly ZERO at
   the contact distance - nothing keeps a correctly-spaced pair apart, they may still
   race wheel to wheel - and once they separate, relative speed crosses the 0.2 gate
   and the branch stops running for them. The per-frame cap only bounds one frame while
   they are still deeply overlapped.

### Scope error caught before shipping (the reason the condition is not just netplay)

The first version gated on `NetplaySessionActive()` alone, which would ALSO have changed
the **client-server host** - and there both karts are authoritative truth, exactly like
offline, so vanilla's instant park is correct. The precise condition for a stale pose is
"a pair this machine drives only one half of", so the gate is
`NetplaySessionActive() && (!oneLocal || !twoLocal)`. Enumerating the three cases:
offline -> both local -> teleport (unchanged); CS host -> both local -> teleport
(unchanged); CS client -> neither local -> already returned at
[`1166`](../src/racing/race_logic.c:1166) (unchanged); **classic pair -> exactly one
local -> new push**. The change therefore touches classic mode only, which is what the
owner asked to keep working, and touches nothing that was already correct.

### Honest limits

`gNetContactPushPercent` (default 15) and the 0.8 cap are **unmeasured first guesses**,
marked `ponytail:` in code and exposed in Developer for the rig to settle. Pre-existing
behaviour deliberately preserved: this branch returns before the bump `0x19008001`
sound (as vanilla did), so side-by-side contact has the bump visual but no clunk - not
a regression, and someone will otherwise "fix" it. No unit test: the self-check
harness is pure-protocol by design ([`tests/net_selfcheck.cpp`](../tests/net_selfcheck.cpp:1)
includes no engine headers), and the non-trivial part here is control flow over `Player`
globals, which cannot be extracted without inventing an abstraction to test. The
runnable evidence is the sign invariant at `:1209` plus the rig.

### Run 11b follow-up, closed: the REMOTE follow experiment was aimed at the wrong thing

Run 11b ended by recommending that the remote follow be swept in classic mode, on the
theory that bump disagreement is remote pose error crossing the 6-unit threshold. The
sweep happened and reported no perceivable difference between 25 % and 100 %; Run 12
first appeared to explain that, and Run 13 then explained Run 12. The slider is kept as a
diagnostic and, since Run 13, as the shipped fix's control surface.

## Run 12 RETRACTED: the low-relative-speed branch is a rare path, and my push made
## contact weaker rather than better

Run 12 claimed side-by-side contact was mis-resolved because the branch at
[`race_logic.c`](../src/racing/race_logic.c:1277) teleports instead of pushing. Replaced
by Run 13. Two independent measurements killed it:

1. **The branch barely runs.** With the `[KartContact]` instrument in place, real contacts
   measured 0.9-3.7 units of gap change per sample (samples ~2 ticks apart), against the
   `0.2` units/tick gate that selects the low-relative-speed branch. Real bumps take the
   impulse branch, which Run 12 never touched.
2. **Where the branch did run, the change was strictly weaker.** Penetration at real
   contact is only 0.3-1.5 units, so `penetration * 15 %` applied 0.04-0.11 units/tick
   while a kart travels ~1.85 units/tick: 2-6 % of kart speed, replacing an instant
   separation. That is what "it doesn't do anything" meant.

Reverted to vanilla, with a comment at the site telling the next reader it was tried and
measured rather than merely disliked. `gNetContactPushPercent` removed from code and menu.

## Run 13: "they are not in the same place most of the time" - measured, and it is the
## follow filter's steady-state lag, not the network

The owner's own framing of the three-day problem, after Run 12's null result: karts are
not co-located ("Luigi in front while Mario is in front at the same time"), a bump is
visible on one screen only, and a remote kart sometimes is not on screen at all.

### Measurement: same kart, same instant, both machines

Both instances run on one PC, so their log timestamps share a wall clock and can be
matched directly (a real two-PC game would need clock sync; this rig does not). For one
kart: the machine that SIMULATES it logs it as `me=`, and the other logs the same kart as
`pw=`. Distance between the two at matched time is the disagreement about where that kart
is. Splitting it along vs across the direction of travel distinguishes a lag from noise.

| kart, as drawn by the non-owner | median | p90 | max | along-track | across-track |
|---|---|---|---|---|---|
| Mario (drawn on client) | 3.0 | 25.1 | 34.5 | 11.3 | **0.3** |
| Luigi (drawn on host) | 2.0 | 14.8 | 23.1 | 6.7 | **0.3** |

Two facts decide the diagnosis. The error is almost entirely **along the direction of
travel** - a systematic lag behind the moving owner, not jitter, not a lateral offset. And
transport is NOT the cause: snapshot `age` in the same logs is median **0 ms** on
loopback, so this lag is manufactured locally by our own follow filter.

A steady-state lag explains all three symptoms with one cause. Both players see the other
kart behind where it is, so when karts are near each other each screen shows its own kart
in front. Contact tests run against that lagged pose, so each machine's overlap test
disagrees with the other's (measured: `[KartContact]` agreed on **2 of ~38** contact
events, 9 host-only vs 31 client-only). And a kart drawn a full length off its true
position walks in and out of the rear/horizontal view cone - the "not on screen" report,
which had previously produced four separate wrong theories.

### The mechanism, and why 25 % was the wrong constant

An exponentially followed target moving at constant speed settles `(1/alpha - 1)` follow
steps behind it. At `kFollowAlpha = 0.25` that is **3 steps**, and dead reckoning
(`kLeadFactor`) advances the aim point by about one step, so the residual is roughly 2
steps per ~1.7-unit snapshot interval - units, i.e. a whole contact band of 6.0. Notably
this is a LAG, so unlike jitter it never averages out while driving straight, and the
older "5-7 units" cross-machine figure was the same quantity all along, mis-attributed to
the network. Pinned by `TestFollowSteadyStateLag` in
[`tests/net_selfcheck.cpp`](../tests/net_selfcheck.cpp:1), which checks the closed form
against a simulation of the actual follow step rather than trusting the algebra.

### Fix: raise the default follow to 75 %, and say so in the default

Default `gNetRemoteFollowAlphaPercent` 25 -> 75, in both the runtime read
([`NetPuppet.cpp:2003`](../src/engine/network/NetPuppet.cpp:2003)) and the Developer
widget, which must agree or the menu misreports behaviour. Predicted effect: lag falls
from ~2 steps to ~1/3 step, i.e. from a full contact band to a fraction of a kart box, so
the two machines should agree about contact far more often and the phantom in/out of the
view cone should go away. Verified the instances' `config.yml` do NOT pin the old value,
which would have silently overridden the new default and made the test meaningless.

`kFollowAlpha = 0.25f` stays as the compile-time default for the other callers; only the
netplay-tunable path moved. Deliberately NOT 100 %: at 100 % there is no smoothing left,
and uneven packet arrival then shows as visible steps in the remote kart's motion.

### Run 13 CORRECTED BY ITS OWN INSTRUMENT: alpha was not the lever

The prediction above was wrong and the owner's "I don't see a difference" was right. Two
clean per-machine measurements, both from ONE log line on ONE machine (no cross-machine
clock pairing, so the 167 ms probe spacing cannot leak in):

| remote kart, drawn position vs the raw snapshot (= truth on loopback) | value |
|---|---|
| error while the owner is moving | median **20.9 units**, p90 23.0 |
| sign of the along-track component | **100 % of samples BEHIND**, 0 % ahead |
| across-track component | 0.3 units (so it is not a heading error) |
| owner speed, measured from log timestamps | 311 units/s |
| => **time lag behind the owner** | median **66 ms**, p90 69 ms |

Measured WITH the 75 % default already in force (binary 12:50, log 11:59, no cvar pinned in
either instance's `config.yml`). So raising alpha 25 -> 75 did not remove the lag, and the
mechanism story above - "(1/alpha - 1) steps, so 75 % lands under a unit" - does not
describe what this code actually does. The formula is right; the thing it was applied to is
not the dominant term. 75 % is left in place: it is defensible on its own terms and no
clean alpha A/B exists yet (see the split-race method below), but it is NOT to be
represented as the fix.

Two of my own analysis errors are recorded here because they each produced a confident wrong
number and cost a race each:

1. A cross-machine POSITION comparison matched samples 167 ms apart while a kart travels
   ~9 units per 167 ms, so its "median 3.0 / p90 25 units" spread was mostly sampling
   travel. The event-driven `[KartContact]` agreement (2 of 38) is unaffected by this.
2. A pooled median of 2.2 units looked benign because half the samples had a STOPPED owner,
   where the drawn position is trivially correct. Conditioning on the owner moving is what
   exposed the 20.9.

### The measurement that decides which lever matters, and why it needs a fresh race

Is 66 ms the filter eating lag, or are the snapshots themselves arriving ~15 Hz?
`kStateIntervalMs = 16` (`NetSession.cpp:43`, ~60 Hz), so a 66 ms lag would be ~4 snapshots
stale and alpha WOULD be the lever. But the arrival rate measured off the old logs came out
**167 ms - exactly the probe spacing**, which is an aliasing artefact, not a measurement:
with a 10-tick grid nothing faster than 6 Hz is observable. The two hypotheses need
different fixes and the old logs cannot tell them apart.

So the probe grid is now a cvar, `gNetPuppetDebugEvery`, defaulting to **1** (every tick,
~17 ms) instead of the hardcoded 10. The probe is already gated on `gNetPuppetDebug`, so
this only costs log volume. Until that cadence is resolved, alpha tuning is blind.

### Instrument moved in-process: `rawerr=` and `lead=` (`NetPuppet.cpp` probe)

Reconstructing this from text logs produced three wrong figures (units of `spd=`, sampling
interval, clock pairing), so the two numbers are now computed INSIDE `UpdatePuppets` from
the same variables the follow step used:

- `rawerr=` - drawn position minus the RAW snapshot position. This is the error the player
  sees. `err=`, which every earlier analysis used, is the distance to the LEAD-ADVANCED
  target: it read 4-5 while the kart was really ~20 units behind truth. That is why the
  problem stayed invisible for so long in a log that prints an error field.
- `lead=` - how much dead-reckoning advance was applied that frame, so a large `rawerr` can
  be attributed to the filter or to the lead rather than guessed at.

Verified present in the shipped binary by string search, and all three exes re-synced to one
hash. Note the near-miss: the two format specifiers were added and BUILT AND SYNCED before
their argument list, which would have printed every later field shifted by two (UB, and
`snprintf` pairs are unchecked here). `tools/check_probe_args.ps1` now counts specifiers
against arguments for exactly that class of mistake.

### Method for the next race (one race, no re-launch, answers both questions)

`gNetRemoteFollowAlphaPercent` is a live cvar in Developer, so a single race can A/B it:
drive ~90 s at 75, change the slider to 100 mid-race, drive ~90 s more, and score with
`tools/netplay_pose_lag.ps1 -SplitMMSS <the change time>`. It reports snapshot arrival
cadence, `rawerr`, `lead` and the time lag for each half. If cadence comes back near 60 Hz,
the filter is the lever and the number to push is alpha; if it comes back near 6-15 Hz, the
filter is innocent and the pacing/send path is the thing to fix - no alpha can recover a
snapshot that never arrived.

### Closed: the shared-truth step shipped (Phase C, protocol v21)

The kart-bump broadcast described here is DONE and rig-verified: `ItemEvent::KartBump`
carries the pair and is applied on both sides inside the shared 30-tick window, each
machine still moving only its own kart. It was built after the cadence question was
answered, as this note required - the cadence answer was that the span must be measured in
milliseconds, not frames (see `plans/classic-contact-plan.md`, B3b). Numbers: 6 host + 7
client applications in one race, no duplicate pairs, and peer-only contacts with no
matching local `[KartContact]` confirmed the event catches what one side's stale pose
misses.

**The offset that remains is the buffer, not a bug.** A remote kart is drawn one snapshot
behind by construction (`t = (now - arrivalMs) / intervalMs` in `UpdatePuppets`); ~33 ms
of travel at the 30 Hz snapshot rate. That is the floor - do not tune it away with a
predictor, and do not measure the interval in frames (with a 60 fps renderer fed by a
30 Hz sender the frame gap alternates 2, 1, 2, 1 and the interpolation freeze-jumps).
Both pin numbers belong in `tests/net_selfcheck.cpp`.

## Run 10: drift charge tier (v20) + is client-server the wrong architecture?

"Smoke never goes white -> yellow -> orange, so no speed-buff feedback." The tier is
`player->driftState` (0/1/2+, chosen when a puff SPAWNS: `set_drift_particles`
`code_80057C60.c:2600-2618`) and the bigger 32x32 puff comes from
`driftDuration >= 0x32` (`render_player_drift_particles:4825`). Both are written only
by `func_8002A8A4` (`player_controller.c:893`, called from the movement path at
`:3870`) and `func_8002C11C` (`:1484` from `:1864`) - i.e. only on the machine
simulating the kart. A puppet sits at 0 forever, so its smoke was stuck on white
however long it drifted. v20 mirrors both bytes (`driftState`, `driftTimer`) and
copies them un-eased in the same per-frame follow block as lean/steer.

Important correction to the framing "no speed buff": the buff itself was never
missing. `func_8002A79C` (`:869`, gated `PLAYER_HUMAN && !PLAYER_CPU`, which the host
HAS for a guest kart) grants the `0x100` mini-turbo when the drift is released, so
the host really does accelerate that kart and the client sees it as a real speed
change one snapshot later. What was missing was only the CHARGE VISUAL that tells you
the buff is armed - hence "it drifts but nothing builds". The mini-turbo CHIRP
(`func_800C9250`, `:877`) still plays only on the host: same one-shot-audio gap as
the hop, see run 9.

### Architecture: is client-server the wrong choice?

Honest assessment after 10 runs, stated as a trade rather than a verdict.

Every fix in runs 8-10 has been the same fix: vanilla computes a movement-path value
locally (`unk_0C0`, `unk_078`, `driftState`, `driftDuration`, hop velocity, the one-
shot sounds) and a puppet - which runs no movement path by design - has to be fed it
over the wire. That is the real cost of authoritative-host mode, and it is open-
ended: any future mechanic (slipstream, fallout, K.O. reset) needs the same treatment.
What it buys is one shared, non-negotiable world state: identical ranks, identical
item rolls, one set of shells, race ends on both screens.

The alternative already in the tree (classic) is the mirror image: each machine runs
its own kart's REAL physics, so input feel is native and every one of the fields above
is free, but the two simulations drift apart - which is exactly the item/rank/
end-of-race divergence Phase 0-4 was built to kill.

So neither is "wrong"; each pays for what the other gets for free. The endpoint that
gets both is **client-side prediction with reconciliation on the client's own kart**
(plan Phase 4): the client runs its kart's real local physics immediately, the host
stays authoritative for everything else, and the client is corrected when it
disagrees. That is the standard racing-game answer and the only one that makes the
client's own kart feel native. It is a real piece of work, not a patch - the honest
recommendation is to playtest v20 first: on wired LAN at 2 players the current lag is
~one snapshot (~33 ms), and if that feels acceptable, Phase 4 is optional polish. If
drifting still feels wrong at 33 ms, Phase 4 is the fix and no further mirroring
will help.

Still open, and it needs evidence rather than more code: **item use not visibly
working for a client in a small (2-player) session.** The path is
client Z press -> Input packet -> host `check_player_use_item` -> `player_use_item`
-> item event broadcast -> peers spawn the replica. Read end-to-end the wiring looks
right (the host has the guest as PLAYER_HUMAN and `NetApplyRemotePads` clears the
puppet bit so item ownership follows the sim), so the failure is probably in one
link and the two per-instance logs will name it: the host must show `[NetInput]
btn=...Z...` plus a use/item event, and the client must show the event arriving.

**Rig checklist (run 5):** both screens keep the SAME karts side by side through a full
race; the guest sees its item exactly when the host rolled it; exactly one machine's
shells exist on both screens; the race ends on BOTH screens when the first kart finishes
3 laps; guest START still cannot pause the host. If the guest's kart feels laggy on
wired LAN, that is the accepted cost of Phase 2b, not a regression - the fix is
client-side prediction with rollback (Phase 4), not a second sim.
