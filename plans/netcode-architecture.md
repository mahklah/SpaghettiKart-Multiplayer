# Why client-server feels bad, how modern racers solve it, and the version that fits this engine

> **Retired 2026-12-21:** This document is historical. The client-server model was
> removed in favor of classic netplay; see [`plans/remove-client-server.md`](remove-client-server.md).

Written after run 10, when drift smoke finally escalated white -> yellow -> red and the
cost of the current architecture became undeniable: massive rubber-banding, the kart
sinking into the ground, and control delay on the guest's OWN kart.

## 1. What is actually wrong (and it is not a bug)

In client-server mode the guest's kart is simulated on the host. The guest machine only
draws it. Therefore:

* every steering input costs a network round trip before it affects physics;
* every pose the guest sees is at least one snapshot old (~33 ms on wired LAN);
* the follower has to chase that stale target, which is what rubber-banding is.

No amount of mirroring fixes this. Runs 8-10 (lean `unk_0C0`, steer `unk_078`,
`driftState`, `driftDuration`) each made the *look* more correct while leaving the
latency untouched - they were polish on a mode whose core feel cannot be patched.
Two of them actively hurt:

* `kFollowAlphaY = 0.8` (added to fix hop height) y-snaps the kart toward a stale host
  altitude. That is the "kart floating into the ground" report. **Revert.**
* The drift tier now rides on a sim 33 ms behind, so the charge visual pops in bursts.

## 2. How modern games do it

The universal answer is: **never make the local player wait for the network.** Three
mechanisms, always in combination:

```mermaid
flowchart LR
    subgraph Local [Local machine]
        IN[player input] --> PRED[predict immediately<br/>run own kart physics]
        PRED --> DRAW[render own kart now]
        PRED --> BUF[input ring buffer<br/>tagged with sequence number]
    end
    subgraph Net [Network]
        BUF -->|input + seq| AUTH
        subgraph Auth [Authority]
            AUTH[simulate / validate] -->|authoritative state<br/>last sequence accepted| SNAP
        end
    end
    subgraph Reconcile [On snapshot arrival]
        SNAP --> CMP{disagreement<br/>above epsilon?}
        CMP -->|no| KEEP[keep predicting]
        CMP -->|yes| REW[rewind own kart to<br/>authoritative state at that seq]
        REW --> RSIM[re-simulate the inputs<br/>buffered since that seq]
        RSIM --> DRAW
    end
```

1. **Client-side prediction** - the local player's inputs are applied to the local
   copy of their own entity *the same frame they happen*. Latency to your own kart:
   zero. This is the part that is currently missing.
2. **Reconciliation** - when an authoritative state arrives, it is stamped with the
   input sequence it incorporates. Everything predicted after that is wrong-by-
   definition and gets either rewound-and-re-simulated (**rollback**, Rocket League,
   GTA, Valve) or eased toward over a few hundred ms (**dead reckoning**, cheaper,
   no re-sim needed). The important discipline: correct *gently* and only past an
   epsilon, because snapping is exactly the rubber-band we are trying to kill.
3. **Entity interpolation for everything you do NOT own** - remote karts are drawn
   100 ms in the past, between two received snapshots. Never extrapolated without a
   bound. This is what `NetPuppet`'s follow block already does, and it is correct.

Two extra things racing games add, which matter more here than rollback:

* **Own-entity authority is usually delegated, not enforced.** Nobody needs to arbitrate
  where your kart is: your position is only ever *yours* until it interacts with
  something. So the authority validates the expensive derived facts (lap count,
  progress, rank, item possession, whether a hit landed) rather than the 60 Hz pose.
* **Slow signals are authoritative, fast signals are local.** Rank/lap/item = the
  things that must agree, and they change a few times per race. Pose = changes every
  frame and tiny disagreements are invisible. Pay the latency only where correctness
  actually matters.

## 3. Why it is hard in THIS engine specifically

Rollback inverts to: `snapshot(all state) -> rewind -> step(forward) -> compare`.
That requires a kart update that is a pure function of a state you can copy. MK64 is
not that:

* [`player_controller.c`](src/player_controller.c) is ~4700 lines whose movement path
  reads and writes dozens of globals (`gPlayerLastVelocity`, `D_8018CE10`, surface
  height caches, `gPlayerPathY`, camera state), so a snapshot is not one struct.
* Items/actors mutate the player *inside the actor update* (a shell writes
  `copy_collision(&player->collision, &shell->unk30)`,
  [`green_shell/update.inc.c:249`](src/actors/green_shell/update.inc.c:249)). Kart
  state and actor world state are entangled, so re-simulating a kart re-simulates the
  item world with it.
* It is fixed-timestep 30 Hz with frame interpolation layered on top
  ([`FrameInterpolation.cpp`](src/port/interpolation/FrameInterpolation.cpp)); a rewind
  has to roll back interpolated render history too or it visibly stutters.
* `random_int()` is used inside movement (hop selection, particle jitter), so
  re-simulation is not deterministic without a per-player RNG stream.

The genuine good news: ghosts/replays already prove input-driven re-simulation works
here ([`replays.c:218`](src/replays.c:218): stick X/Y + A/B/Z/R + frame counter, fed
into a `Controller` each frame). The catch is ghosts replay a whole race in a pristine
scene; they never rewind a live one. So "step a kart forward from recorded inputs" is
proven, "snapshot and rewind a live kart" is the missing piece and the expensive one.

## 3b. Measured: the two simulations do NOT drift (a claim that needed retiring)

Twice in this project the "seconds of desync" complaint was answered with "the two
machines drift apart over time". Measured on the 2026-12-01 03:59 run instead, both
instances logging `fps~` and `timer=` (race clock) every 2 s:

    HOST   03:59:30 30fps 22.8   03:59:32 24.8  ... 03:59:56 48.8
    CLIENT 03:59:30 30fps 22.8   03:59:32 24.8  ... 03:59:54 46.8

Identical to the last tenth of a second across 26 race-seconds. The race clock is
locked 1:1 to wall time on both (26 s of race in 26 s of wall) and the two agree, so
**there is no clock drift and no simulation-rate mismatch** in a race where both
machines sit at the same 30 fps x 2 ticks.

An earlier pass of this same analysis reported "2 race-seconds of drift". That was
wrong and the mistake is worth writing down: the sample pairs were matched by
NEAREST wall clock, the two instances' log clocks are ~2 s out of phase because each
logs on its own 2 s boundary, so nearest-neighbour paired a host sample at 48.8 with
a client sample two seconds earlier at 46.8 and called the 2 s a drift. Pairing on
equal race clock shows the truth. Any future "they drift" claim must pair samples by
race-clock value, not by wall clock, or state the phase offset explicitly.

What this retires:

* "The two machines run at different rates and diverge." Not on this rig.
* "Test on two real machines and it will behave." Cannot help. Both instances here
  already run at an identical, stable, matching rate. A real LAN adds LOWER LATENCY
  (good, sub-100 ms) but does not change the structural problem below, and the
  60 Hz pacing that a two-machine rig would engage is a 16 ms effect - one to two
  orders of magnitude smaller than the thing being complained about. Owner's push on
  exactly this scale mismatch was correct and is why the 60 Hz work is now OFF by
  default in the single-PC pair (`--no60hz`).
* The seconds-scale symptom is not drift at all. It is two INDEPENDENT SIMULATIONS
  of the same two karts, each with a locally-dominant own-kart and a lagged,
  extrapolated puppet of the other, arbitrating contact per-machine in
  [`func_802903D8`](src/racing/race_logic.c:1139). When the puppet pose is 100-150
  units off (measured in the same run: karts ~130 units apart and trading places),
  each screen legitimately believes its own kart is ahead, and no amount of faster
  ticking changes which kart each machine is simulating.

That is the real argument for one-simulation-per-kart (client-server, Phase 2b), not
for a higher tick rate.

### 3c. Measured: the puppet pose is systematically further off than the contact
distance, which is literally why "I bumped him / he didn't" happens

The owner's real complaint is not ranks, it is *"people not bumping into each other,
not having that head-to-head race."* That is answerable with a number, because the
kart-vs-kart overlap test
([`func_802903D8`](src/racing/race_logic.c:1140)) fires at
`(box1 + box2) - 5.0 = (5.5 + 5.5) - 5 = 6.0` units of separation
([`gKartBoundingBoxSizeTable`](src/engine/kart_attributes.c)) and reads
`gPlayers[].pos` - the puppet's *smoothed render pose*, not the owner's true pose.

Measured on the 2026-12-01 classic run by pairing, at matched wall clock, each
character's position on its OWNER's machine (pid 0 there) against the same
character's PUPPET position on the other machine (pid 1 there):

    Mario  (host owns, client puppets):  mean error 7.5 units, median 6.4, max 22.1
    Luigi  (client owns, host puppets):  mean error 9.2 units, median 6.3, max 34.1

Contact distance is 6.0. In 13/27 and 14/27 samples the puppet's pose error *alone*
exceeded the entire distance band in which a contact is detected, meaning the two
machines' computed kart separations differed by more than the test's own tolerance -
for those samples the verdict "touching / not touching" is decided by whose screen you
are on. (Not that every such sample flips a real bump - only that the error is the
right order of magnitude to make the outcome machine-dependent, which is the
definition of the bug.) That is the "no bumping / fake head-to-head", not lag in the
vague sense.

It is not a mystery constant - it is exactly the lag the smoothing model predicts. An
exponential follow at `kFollowAlpha = 0.25` at 30 fps tracks a constant-velocity target
with steady-state lag `v * (1/alpha - 0.5) = v * 3.5` frames = ~117 ms; at the measured
kart speeds of 2.0-3.2 units/frame that is **7-11 units of position error**. The
measured mean (7.5-9.2) is that lag. Dead reckoning (`kLeadFactor = 1.0`) is supposed to
cancel exactly this term and demonstrably is not cancelling all of it on a turning kart.

The point that settles the architecture question: **this is structural to classic
mode, not a tuning gap.** In classic each screen draws its own kart from a local sim
and the other kart from a 117 ms-smoothed puppet, so the overlap test compares a live
kart against a stale pose and the two screens' verdicts cannot be reconciled - there
is no shared world to reconcile against. A real LAN makes the 117 ms somewhat smaller
but keeps the asymmetry (live own-kart vs smoothed other-kart) that guarantees the
disagreement. Client-server mode (Phase 2b) removes the asymmetry by construction:
both screens draw BOTH karts from the host's single sim, so both run the overlap test
on identical positions and agree on every bump - at the cost of the guest's own kart
reacting one snapshot late.

So the honest answer to "would a real LAN client do better": in classic, marginally
(smaller lag, same structural disagreement). In client-server, yes, but because of
the one-simulation architecture, not because the wire is fast - and that mode is
testable on this one PC right now via `netplay/cs_pair.bat`. The owner has been
running the classic pair, which is the arrangement this measurement shows cannot
produce a reliable head-to-head.

**Local-authoritative own kart + the event/authority layers already built + soft
reconciliation on slow signals only.** This is classic netplay's physics model with the
correctness work from Phases 0-4 kept on top:

| Concern | Who decides | How it crosses the wire | Status |
|---|---|---|---|
| Own kart physics, feel, lean/drift/hop/sound | the owning machine | not streamed at all | **classic mode already does this** |
| Remote karts | their owner | snapshot + interpolate | already works, correct as-is |
| Item *roll* | host, seeded | `ItemEvent` / window mirror | built (Phase 3) |
| Item *use* and hits | owner of the kart, reported | `ItemEvent` + hit report | built (Phase 3) |
| Lap / progress / rank | host, stamped | rank in State packet | built (Phase 2) |
| Race end | host | finish broadcast | built (Phase 4) |
| Own-kart sanity | owner, corrected if far off | slow signal only | **the one new piece** |

The physics model flips from "host simulates all" to "each machine simulates its own
kart, host still owns the derived facts". The gates that encode that choice are
remarkably few, all keyed on one flag: `ClientServerRace` - 12 sites in
[`NetPuppet.cpp`](src/engine/network/NetPuppet.cpp:1764) (`csHostOwnsGuests`,
`ownKartIsPuppet`, `hostDrivesIt`, `broadcastAll`) and 5 in
[`NetSession.cpp`](src/engine/network/NetSession.cpp:1285). Everything Phase 0-4 built
was originally built on classic's data flow, so it survives the flip; the part that
must be re-enabled is the pieces currently wired *behind* the puppet flag, chiefly the
own-kart item-window mirror ([`NetPuppet.cpp:1895`](src/engine/network/NetPuppet.cpp:1895)).

Why this is likely the right call for a *casual* racer: the divergence that actually
ruined classic mode was items and ranks and race-end, and those are all now host-owned
slow signals. Position disagreement between two machines simulating different karts is
invisible in an arcade racer as long as nobody is arbitrating a shared collision -
and shell/banana hits are already resolved by reporting them to the victim's machine,
which is precisely the "each side applies hits to its own kart" model classic needs.

Cost: a kart's collision *with your own kart* is resolved on your machine, so a bump
can feel slightly different to the two players. That is the accepted trade in every
dead-reckoning racer, and in MK64 it mostly determines who spins, not who wins.

## 5. Honest ranking of the options

| Option | Own-kart feel | Cross-machine agreement | Work |
|---|---|---|---|
| Classic as it stands | native | poor (the original bug farm) | none |
| Client-server as it stands | ~1 snapshot late, rubber-bandy | excellent | done, this build |
| **Classic physics + host slow-signal authority** | **native** | **good on the things that matter** | **re-plumb ~17 gates, no new netcode** |
| Full rollback prediction | native | excellent | high: snapshot/rewind of entangled globals + per-player RNG |
| Delay-based netcode (input delay, like FGCs) | consistent, still late | excellent | medium; still adds latency by design |

Recommendation: option 3. Reach for rollback only if, after option 3, collision
disagreement turns out to matter more than expected.

## 5b. Is 30 Hz the problem? (measured, and the answer is "mostly no")

`NetSession.cpp:35`: `kStateIntervalMs = 33` - snapshots are 30 Hz. The important part:
line 466-467 shows the CLIENT'S INPUT uses that same 33 ms constant. So a steering
movement waits up to 33 ms to leave the guest PC, waits network time to reach the host,
and the resulting pose waits up to another 33 ms to come back as a snapshot. On wired
LAN that lands somewhere around 70-90 ms for a guest's own kart, which is a lot for a
kart you are steering.

Two conclusions, and they matter for what to change:

* Raising the tick rate (33 -> 16 ms, i.e. 60 Hz) is a cheap, low-risk improvement
  worth doing **once** - it roughly halves that sampling jitter, and the wire cost is
  small (the packets are tiny). But it does NOT make the guest's own kart feel native,
  because the physics is still not running on the guest PC. Tick rate shrinks the
  symptom; only moving the simulation fixes the cause.
* In classic mode the tick rate barely matters, because your kart is simulated locally
  at full framerate regardless of how often snapshots arrive. Snapshots only carry
  remote karts and events there. That asymmetry is the whole argument: **the mode where
  rate helps is the mode we should not be in.**

## 5c. Bumps: the instinct is right, and half of it already exists

`race_logic.c:1156-1163` - a kart-vs-kart separation routine already runs in classic,
built the way modern racers do it: when two karts overlap, EACH machine pushes ITS OWN
kart clear by half the overlap, and no machine is ever told where to put a kart it does
not own. So separation is real on both screens and never rubber-bands. The known gap
recorded there: the `0x8000` bump *effect* bit is set locally and never crosses the
wire, so the bump animation plays on one screen only. Vanilla's own two-player bump
routine (`func_8002B8A4`, `player_controller.c:1262`) is dead code marked UNUSED, so
there was nothing to reuse.

What "completely wrong when close" most likely means, in order of suspicion:
1. each machine only ever sees the OTHER kart ~33 ms late, so the overlap it measures
   is not the overlap the other player sees, so the two karts resolve differently and
   can end up inside each other;
2. the bump visual only firing on one screen;
3. item hits resolved by position that was already stale.

Fix for (1) is not a tick-rate bump: it is a small **referee** - when the two machines
disagree about an overlap, the host (or the kart that was rear-ended) decides the
outcome once and both apply it. That is the "have some authority in that" idea, applied
to the one event that needs it instead of to every frame of position.

## 6. What was actually done (run 11), and where it deviated from the plan above

Four changes were agreed. Two turned out to be unnecessary once measured, and one
was replaced by a smaller fix that targeted the real cause. Recorded because the
audit is the useful part.

1. **Reverted `kFollowAlphaY`.** All three axes follow at 0.25 again. The stiffer
   vertical constant was snapping the puppet onto a stale surface height - the
   "kart floats down into the ground" report. The flattened hop it was meant to fix
   was the honest symptom of interpolating a quantity that should not be
   interpolated; chasing it with a faster follow was the wrong move.
2. **"Classic physics back" needed no code.** `netplay\host_classic.bat` /
   `client_classic.bat` already pass `--classic`, in which every machine simulates its
   own kart locally at full framerate. The client-server gates are all keyed on
   `ClientServerRace`, so classic never touches them. Nothing to flip: the mode the
   plan recommended was already selectable and already correct.
3. **"Re-point the authority layers" also needed no code.** Audit result: the layers
   are NOT client-server gated. `BroadcastItemEvent` only requires
   `SessionState::Racing` (`NetSession.cpp:531`); rank stamping runs for any non-host
   (`:1292`); race-end hooks are role-based. In classic each machine legitimately owns
   its own kart - real `PLAYER_HUMAN`, real item window, real physics - so the
   puppet-mode mirrors are simply not needed there. Option 3 was already the shipping
   behaviour, not a future state.
4. **Tick rate: done.** `kStateIntervalMs` 33 -> 16 (~60 Hz) for both pose snapshots
   and client input (`NetSession.cpp`). The pre-existing comment confirmed nothing else
   keys off the cadence, so no timeout behaviour moved. Ceiling noted in the comment:
   `NetSession::Tick` runs once per rendered frame, so a machine pinned at 30 fps does
   not actually reach 60 Hz.
5. **Bump referee: replaced with a smaller, better-targeted fix.** Reading
   `func_802903D8` end to end showed the referee idea was already implemented in the
   Phase 3 work, correctly: each machine sets the bump effect on and pushes ONLY its
   own kart (`race_logic.c:1235-1240`, `:1252-1261`) and plays its own bump sound.
   That is owner authority per kart - exactly the modern pattern - so a second
   authority pass would have been redundant machinery.

   The actual defect was one line away: the routine decides what a bump DOES from
   `velocity[other] - velocity[mine]` (`:1177`), and **a puppet had no velocity at
   all**. `pl->velocity` is never written by the puppet layer, so every remote kart
   read as parked: rear-ending someone and being hit head-on were indistinguishable
   and both got the gentlest push. That is a far better explanation for "when people
   are close it is completely wrong" than a missing referee.

   Fix: the layer now records each puppet's achieved displacement per frame and
   exposes it through `NetKartVelocity(pid, out[3])`, which the bump routine prefers
   over `player->velocity` for a puppet. Displacement is used rather than a
   speed+heading reconstruction because the engine stores velocity as
   displacement-per-frame (`nextX = posX + velocity[0]`, `player_controller.c:1982`)
   and the follow step moves `pos` by exactly that kind of amount once per
   `push_frame` - same units for free, and no `sins`/`coss` convention to get wrong.

   Deliberately NOT written into `pl->velocity` itself. `func_80028864` dispatches to
   the movement integrator on a camera test, with no `PLAYER_CPU`/`PLAYER_HUMAN` gate
   (`player_controller.c:337-351`), so the integrator still runs for an on-screen
   puppet; a nonzero `pl->velocity` there would be added to `pos` by the integrator
   AND re-measured by the follow step next frame, compounding without bound. A
   puppet's velocity has been silently zero this whole time and that is what kept the
   path inert. Teleports (respawn, handoff) zero the stored value so they cannot read
   as a 4000-unit supersonic collision.

## 5d. Run 12: "enforce 60 Hz" - what it actually takes

Raising the tick rate sounds like one number, and the first attempt (`kStateIntervalMs`
33 -> 16) was a no-op. Two measured facts explain why:

* The `push_frame` loop is the thing that calls `NetSession::Tick`, and it runs at
  `gInterpolationFPS` - logged as `fps~30`. A 16 ms send gate inside a 33 ms loop
  still sends every 33 ms.
* `process_game_tick()` runs `gTickLogic` TIMES per `push_frame` (`main.c:740`,
  default 2). So the sim was ALREADY 60 steps/s while the network only saw 30 frames.
  The two dials are coupled: 60 fps at `gTickLogic = 2` would run at DOUBLE speed.

So net racing now pins 60 fps x 1 tick (`NetPuppet::Tick`, `gNetNetplay60Hz`, default
on): the same 60 logic steps/s, twice as many network samples and puppet updates.
Game-speed parity is not assumed - the race clock (`gCourseTimer += TRACK_TIMER_ITER`,
`main.c:681`) and the kart-vs-kart collision pass are BOTH inside `process_game_tick`,
so 60x/s before and after.

Two defaults, one setting - a bug worth naming because it is invisible in code and
obvious on screen. `CheckboxOptions::defaultValue` is `false` unless you say
`.DefaultValue(true)`, and `CVarCheckbox` only READS that default (it never writes
it back). The widget asked "is it on?" with a default of false while the pacing code
asked the same cvar with a default of 1 - so the box displayed unticked for a feature
that was actually running. Fixed by giving the widget the same default the runtime
uses. Any new cvar checkbox whose runtime read defaults to ON needs the matching
`.DefaultValue(true)`, or the menu will lie.

And the netplay bats now pass `--60hz` explicitly (with `--no60hz` as the A/B
escape hatch, edited in BOTH bats of a pair so the comparison stays symmetric). This
is the third instance of the same class of failure - a stale per-instance checkbox
deciding what a run does - which is why every behavioural toggle in a launcher-
driven test gets pinned on the command line rather than trusted to `config.yml`.

Three guards, each because of a specific failure mode:

* **Back off under load.** Logic steps/s are (achieved fps x gTickLogic), so a 60 fps
  request that only lands 40 runs the race at two thirds speed, which would look like
  a netplay bug. Two consecutive 2 s windows below 45 fps restore the saved values and
  set a per-race give-up (without the latch, the restored 30 fps is still < 60 and the
  block re-applies next frame - endless flapping). Most likely to trip with BOTH test
  instances on one PC; irrelevant on two real machines.
* **Never fight the owner.** Restore is keyed on race/cvar only, so raising
  `gInterpolationFPS` by hand mid-race is not undone; it is still restored at race end.
* **`gTickLogic` is restored, not left at 1**, on all three exits (race over, cvar off,
  backed off) via one `DisableRacePacing` - a lone restored 30 fps with `gTickLogic`
  still 1 would run the game at half speed forever.

Known and accepted: `kFollowAlpha` is a per-FRAME constant, so the smoothing window
halves at 60 fps (~133 ms -> ~66 ms of puppet lag). Correct direction - the target is
a stale snapshot - but if remote karts read jittery the fix is a time-based alpha, not
a smaller constant.

### 5e. The 60 Hz request cannot be met on a one-PC test rig, and that HURT

The 2026-12-01 03:36 run, both instances on this machine, vsync left at its default:

    [Net] netplay pacing: 30 fps x 2 ticks -> 60 fps x 1 tick
    [Net] pacing backed off: only 30 fps achieved        <- 4.1 s later
    [Net] netplay pacing off (cannot hold 60 fps): 30 fps x 2 ticks

The request reached the engine (`SetTargetFps(60)` is driven by the same
`GetInterpolationFPS()` the override feeds) but the achieved rate stayed pinned at
30, so for those 4.1 s the race ran 30 x 1 = 30 logic steps/s instead of 60: HALF
SPEED, then a snap back to normal when the pacing retracted. Owner's description of
that run - sluggish for a while, then things resolve - is exactly that signature, so
the pacing feature shipped in this session made the one-PC test rig WORSE for its
first few seconds of every race. Two fixes:

* Detection window 2 s x 2 -> 500 ms x 2 (slow exposure ~4 s -> ~1 s) and the
  threshold 45 -> 55 fps. At 45 the race settles 25 % slow and nobody notices; 55
  only tolerates jitter around the target.
* Direction of failure is deliberate and must stay: raise the frame request FIRST
  and only then drop to one tick, so a machine that cannot keep up is at worst too
  SLOW. Confirming 60 fps before halving the tick count would run 120 steps/s
  during the ramp - a fast-forwarded race is worse than a brief slow one.

Two consequences worth stating plainly rather than discovering later:

1. On a single PC the 60 Hz pacing will essentially always back off, so the feature
   is inert there by design. Its benefit (twice the network samples per logic step)
   only materialises on two machines, or with vsync off. Judging netplay FEEL on one
   PC with two windows is judging a half-speed race.
2. `--puppetdebug` was only passed by the client-server bats, so the classic runs -
   the recommended pair - produced no snapshot-age or cull-cone data at all, and a
   "the other kart keeps disappearing" report arrived with nothing to measure it
   against. The classic bats pass it now.

### 5f. Rank log indexing: read it as per-pid, not as "positions"

`[RankDiag] ... engine[0 1]` is `gPlayers[pid].currentRank` in pid order, and pid 0 is
each machine's OWN kart. So host `engine[0 1]` and client `engine[1 0]` are the SAME
standing (both say Mario 1st), not a disagreement - the apparent contradiction cost a
full detour. Sampler is now 500 ms rather than 2 s: a 2 s sampler cannot see a
disagreement window that opens and closes between samples, which is what a
"both screens say my guy is first" report requires.

### Closed after run 11, and how

* **Bump computed twice (closed by Phase C, protocol v21).** A contact EITHER machine
  detects is now broadcast as `ItemEvent::KartBump` (slot + other slot + emitter tick)
  and applied by the peer, with a shared 30-tick per-pair window
  (`KartBumpWindowOpen`, NetProtocol.h) that doubles as the echo filter. Both machines
  judge the contact from their own pose, but the *effect* no longer fires twice. Rig
  evidence: 6 host applications and 7 client applications in one race, zero duplicate
  pairs, and 3 + 4 applications per side with no matching local `[KartContact]` at that
  tick - exactly the contacts only the PEER's pose caught. See
  `plans/classic-contact-plan.md`, Phase C.
* **One-shot SFX, by construction.** The bump visual and sound are applied together in
  the same branch (`effects |= 0x8000` + `func_800C9060`), so the dedupe window that
  stops a second bump animation also stops a second sound - verified by reading the
  apply branch and its comment, NOT by listening on the rig (nobody has ears on both
  machines). The remaining one-shot gap is elsewhere: hop / mini-turbo chirp still fire
  only on the machine running the input path, since no event carries them yet.
* **Client-server mode** is unchanged and still available behind `gNetClientServer`; it
  remains the wrong mode for 2-player feel and is kept only as the strict-agreement
  fallback.

### Still open after run 12 (remote pose)

* **The residual remote-kart offset is the interpolation buffer, and that is the floor.**
  `UpdatePuppets` draws each peer one observed packet interval in the past
  (`t = (now - arrivalMs) / intervalMs`, both measured on this machine), so a remote
  kart is always behind by one snapshot - at 30 Hz snapshots that is ~33 ms of travel.
  It is not removable without knowing the peer's position before its packet arrives.
  Do NOT reinstate a predictor to hide it: three were tried and each became a pulse the
  eye noticed sooner than the offset (see `plans/classic-contact-plan.md`, B3 history).
  If it is ever felt as jitter, the upgrade is a two-interval buffer, not prediction.
* **Do not measure a packet interval in frames.** With a 60 fps renderer fed by a 30 Hz
  sender the gap IN FRAMES alternates 2, 1, 2, 1 for a perfectly even wire; a
  frame-counted span expired a frame early every other interval and produced a
  freeze-then-jump (the owner's 2026-12-02 "host still rubber bands on the client",
  drawn steps 16, 0, 8, 7, 14, 0). The wire's unit is milliseconds. The self-check in
  `tests/net_selfcheck.cpp` pins both the bad and the good law.
