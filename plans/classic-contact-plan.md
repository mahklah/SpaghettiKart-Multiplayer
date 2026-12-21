# Classic contact track: measure the pose, fix it, then share the bump

> **Historical note (2026-12-21):** the client-server implementation referenced below was
> removed. See [`plans/remove-client-server.md`](remove-client-server.md).

Owner decision 2026-12-02. Classic is the shipping mode. The kart offset dilutes the
head-to-head racing, client-server is exact but feels wrong for the guest, and Phase 4
is a project rather than the next spend. So we work classic in three steps, each one
verified before the next builds on it:

1. **Measure** — one instrumented race settles whether the ~20.9-unit / ~66 ms lag is
   the follow filter or the snapshot send cadence. No conjecture, because Run 13's
   correction showed alpha was not obviously the lever.
2. **Fix the pose** — whatever the number points at: time-based alpha, or a corrected
   dead-reckoning lead. Target: a drawn other-kart within ~2 units of its raw snapshot
   while moving, i.e. well under the 6.0-unit contact band.
3. **Share the bump** — a kart-bump event so a contact *either* machine detects is felt
   on both (the `ReportItemHit` pattern). This is the real fix for "it bumps on one
   screen only", because two poses will always disagree briefly in a turn.

Out of scope, byte-for-byte untouched: client-server mode and its knobs
(`gNetOwnFollowAlphaPercent`, the CS own-kart puppet path), Phase 4, rollback.
Anything new is gated on a classic pair (`SessionRacing() && !ClientServerRace()`), so
the CS branch cannot see it.

## What already exists (verified in code, not assumed)

- Snapshots and Input both on `kStateIntervalMs = 16` (~60 Hz) —
  [`NetSession.cpp:43`](../src/engine/network/NetSession.cpp:43).
- Probe fine grid `gNetPuppetDebugEvery` defaults to **1** —
  [`NetPuppet.cpp:2384`](../src/engine/network/NetPuppet.cpp:2384); `rawerr=`/`lead=`
  are computed in-process at [`NetPuppet.cpp:2496`](../src/engine/network/NetPuppet.cpp:2496).
- Scorer [`tools/netplay_pose_lag.ps1`](../tools/netplay_pose_lag.ps1) prints arrival
  cadence, `rawerr`, `lead`, and time-lag, split at a mid-race mark.
- `[KartContact]` logger with per-pair throttle —
  [`NetPuppet.cpp:469`](../src/engine/network/NetPuppet.cpp:469), called before any
  early return in [`race_logic.c:1220`](../src/racing/race_logic.c:1220).
- Contact resolution already writes only each machine's own half —
  [`race_logic.c:1164`](../src/racing/race_logic.c:1164).
- Event relay + echo filters + victim-side application — `ReportItemHit` /
  `BroadcastItemEvent` ([`NetPuppet.cpp:2806`](../src/engine/network/NetPuppet.cpp:2806)).

## Phase A0 — instrument the experiment (small code change, no behaviour)

The 2026-12-02 owner test (75% first half, 100% second, both instances) could not be
scored afterwards: nothing in the log records which follow value was active, and the
flip moment is a guess ("around 30 seconds"). The race itself is not lost - the
scorer can run with no split - but every future A/B needs the change on record.
Three tiny pieces, all diagnostic:

1. **`follow=%d`** added to the `[PuppetDbg]` line at
   [`NetPuppet.cpp:2496`](../src/engine/network/NetPuppet.cpp:2496), printing the
   integer `gNetRemoteFollowAlphaPercent` the follow step actually used for THAT slot
   (not the cvar re-read - the resolved `followAlpha`, so the log cannot disagree with
   what ran). One field, no new line.
2. **Change watchdog** at the top of `UpdatePuppets`: a static compare of the cvar,
   and on a change one WARN line
   `[NetCfg] sequencer-follow 75 -> 100 raceT=<gCourseTimer>`.
   WARN because release level is warn (the plumbing note in the multiplayer plan).
   `ponytail:` a single static, no subscription - the cvar only moves by hand.
3. **Scorer auto-split**: [`tools/netplay_pose_lag.ps1`](../tools/netplay_pose_lag.ps1)
   reads the `[NetCfg]` line and splits there; `-SplitMMSS` becomes a manual override
   (its current usage hint to pass `1:30` is misleading - the scorer compares against
   the log's `HH:MM:SS` prefix). If no `[NetCfg]` line exists, report whole-race stats
   and say so, instead of silently scoring one value.

Acceptance: after A0, one race with a mid-race flip scores itself - before/after
`rawerr`, `lead`, cadence per half, and the tick where the mode changed - with no
hand-recorded timestamp.

### A0 — landed 2026-12-02 (diagnostic only)

- `[PuppetDbg]` carries **`follow=%3d`**, printed from the RESOLVED `followAlpha` the
  follow step used for that slot, not a second cvar read; a probe row can therefore
  never disagree with what ran.
- **`[NetCfg] remote-follow A -> B raceT=<gCourseTimer>`** (WARN) fires the frame the
  cvar changes, one static compare, no subscription (`ponytail:` noted in code).
  `gCourseTimer` rather than wall clock because two instances' logs share no clock.
- [`tools/netplay_pose_lag.ps1`](../tools/netplay_pose_lag.ps1) **splits on the first
  `[NetCfg]` line**; `-SplitMMSS` is a manual override (its old `1:30` usage hint was
  wrong - the comparison is against the log's `HH:MM:SS` prefix). No `[NetCfg]` line →
  whole-race stats plus an explicit "no mid-race change observed" note, never a silently
  unsplit A/B.
- Given: `BUILD+SELFCHECK OK`, `follow=%3d` and `remote-follow` present in the shipped
  exe, `tools/check_probe_args.ps1` 36/36 specifiers-arguments (the `rawerr`/`lead`
  near-miss class).

Owner race to score next: 75 % first half, flip both instances to 100 %, second half.
Read BOTH logs - the watchdog fires once per instance and the split times should agree
to within a frame or two; a large disagreement means one instance's flip did not take.

### A (first scored run) — 2026-12-02, classic pair, one PC, 75 % then 100 %

Watchdog fired on both instances (`[NetCfg] remote-follow 75 -> 82 -> 90 -> 100`,
host 16:40:30, client 16:40:33 - a slider DRAG, so a time split would have polluted the
halves). [`tools/netplay_follow_split.ps1`](../tools/netplay_follow_split.ps1) groups
rows by the resolved `follow=` instead, which is immune to drag steps.

| machine | follow | moving rows | rawerr median | p90 | max |
|---|---|---|---|---|---|
| host draws Luigi | 75 | 917 | 5.6 | 7.8 | 14.1 |
| host draws Luigi | 100 | 1121 | 5.4 | 10.7 | 11.6 |
| client draws Mario | 75 | 1035 | 5.0 | 7.8 | 15.2 |
| client draws Mario | 100 | 1230 | 5.0 | 10.6 | 11.7 |

Snapshot arrival, measured from distinct `tgt=` changes per slot: **33 ms median,
p90 34 ms (30.3 Hz)** on BOTH machines - so `kStateIntervalMs = 16` is not reached on
this rig. NetDiag shows `fps~30`: two vsync'd windows on one PC, `push_frame` at 30.

Conclusions the numbers force:

1. **The filter is no longer the dominant error.** `rawerr` ~5 units at ~165 units/s
   is exactly one 33 ms snapshot of travel. Dead reckoning cancels the chase at 75,
   and at 100 there is no chase - both settle at one snapshot age. Alpha cannot go
   below this; **cadence can** (16 ms would give ~2.7 units).
2. **100 % improves the tail, not the median**: the 75 % half produced 14-15 unit
   outliers (filter lag on a speed change); 100 % capped at ~11.7 but raised p90
   (7.8 -> 10.6), which is unsmoothed 33 ms stepping - the honest cost of 100 %.
   This matches the owner's "100 feels better, hard to tell".
3. **Contact agreement improved**: 4 `[KartContact]` events, both pairs AGREED
   machine-to-machine (2 of 2, ~50 ms / 3 ticks apart, all at 75 %), against the
   earlier 2 of 38. n=2 is not proof, but a one-snapshot pose error is consistent with
   the improvement, and it means the shared `KartBump` event (Phase C) is the
   remaining lever, not more pose tuning.
4. **Open discrepancy to keep honest**: Run 13 measured 20.9 units under a nominal
   75 % default; this run measures 5.4. Same nominal default, one-snapshot vs
   two-snapshot error. The 20.9 run's owner was measured at 311 units/s (66-67 ms of
   travel), so speed explains part but not the interval count; treat absolute rawerr
   as rig/speed-dependent and re-measure on two machines.

**Next, before any Phase B code: a vsync-off (or `gInterpolationFPS=60`) pair race on
this rig.** Target cadence ~16 ms, `rawerr` ~2-3 units. If it lands, the offset
question is closed at the rig level and Phase B reduces to a time-based alpha; Phase C
proceeds either way.

### A2 - vsync OFF, same slider sweep (2026-12-02) - the "putting him forward" defect, measured

Owner verdict: host sees the CLIENT kart rubber-banding; as the client you feel nothing;
the slider difference is barely perceptible, 100 % "seems more correct"; and, in his own
words, *"it would be better if the acceleration would sync and the kart would drive as
fast as he does instead of putting him forward every tick."*

Numbers (same split tool):

| machine | follow | moving rows | rawerr median | p90 | max |
|---|---|---|---|---|---|
| host draws Luigi | 75 | 1272 | 4.6 | 9.9 | 14.5 |
| host draws Luigi | 100 | 1275 | **7.4** | 13.3 | **27.9** |
| client draws Mario | 75 | 1204 | 4.7 | 7.3 | 7.9 |
| client draws Mario | 100 | 1251 | **7.1** | 11.2 | 11.8 |

Snapshot interval is STILL 33 ms median - vsync off did not raise the send rate.

**The decisive observation.** At `follow=100` the probe's `rawerr` equals `lead`
exactly (`rawerr=8.3 lead=8.3`), because at alpha 1.0 the drawn position IS the
snapshot plus the lead. So `rawerr` there is not "error" at all - it is the size of the
last snapshot delta, and it alternates:

    8.3  8.2  8.1  15.8  7.7  7.6  14.8  7.2  7.1  13.8  7.0  14.2 ...

i.e. **mostly one logic step of travel (~7-8 units at spd ~4) and, roughly one
snapshot in five, DOUBLE that (~14-16)**. `Spaghetti Kart.log` (host, 16:56:40):
`tgt` advances -693, -685, -677, -661, -654, -646, -639, ... - the -677 -> -661 gap is
16 units where its neighbours are 8. That is the rubber band: one snapshot covers two
frames of movement, the next covers one, and with alpha 1.0 every bit of that
quantization lands directly in the drawn position. At 75 % the chase absorbs it
(rawerr 4.6 vs 7.4) but pays in lag - exactly "the slider barely differs, but 100
looks more correct / less smoothed".

**Root cause: per-snapshot position quantization, exposed by alpha 1.0.** The drawing
is only ever *snapshot + last delta*; between snapshots it stands still, then jumps by
one snapshot's worth of travel. Vsync off makes the sender's frame times irregular, so
the *content* of snapshots becomes uneven (2 ticks / 4 ticks), and the receiver
replays that unevenness verbatim. The client feels nothing because it is flying its
OWN sim continuously - the jitter only exists on the receiving screen, which is
exactly the owner's report. The old `kLeadFactor = 1.0` design was built for a
perfectly even 33 ms stream; it has no defence against uneven content.

**This is a defect in the follow model, not a constant to tune.** Phase B is therefore
renamed in substance: the fix is to draw a puppet as *continuous motion* - advance it
by a velocity estimate every frame, and correct toward the snapshot with bounded
authority - instead of snapping to `snapshot + delta` once per snapshot. Puppets are
inert, so correction cannot fight a local world (run-11 note); it is the one place in
this layer where predict-correct is provably safe. Two implementation tiers:

- **B1 (smallest):** replace `kLeadFactor * lastDelta` with an EMA velocity estimate
  (smoothing kills the doubles; the kart still steps once per snapshot, evenly).
- **B2 (the real fix, what the owner asked for):** predict-correct: store the last
  snapshot + its velocity, advance `pos` by `vel * dt` every frame, and on each
  snapshot blend with gain = the follow slider (so 100 % stops meaning "snap" and
  starts meaning "no correction authority"). This is the textbook entity-interpolation
  shape and matches `FrameInterpolation`'s existing role for local karts.

B2 supersedes B1 for under 3x the code, and reuses the slider as the correction gain,
so the menu keeps meaning. Verify with the same two tools: `rawerr` at 100 should stop
alternating 8/16 and stay ~1 snapshot of travel with no 14-27 unit excursions, and
`[KartContact]` agreement must not regress (it is the shared-bump precondition).

Explicitly NOT doing now: a tick-stamped snapshot format (the fully correct B3,
where the receiver interpolates between two tick-stamped histories - Phase 4
territory). B2 gets ~all the visible benefit with the existing wire format.

### B2 - landed 2026-12-02 (predict-then-correct puppet advance)

`src/engine/network/NetPuppet.cpp` follow step, one rule replaces the old one:

```
V              = (mTargetPos - mPrevTargetPos) / 65536          // per LOGIC TICK
newTarget(now) = rawArrival + V * mTicksSinceSnap[slot]         // zero on arrival
pl->pos       += (newTarget(now) - pl->pos) * followAlpha       // the slider = gain
```

- `mTicksSinceSnap` counts push_frame ticks, reset on every arrival; the extrapolation
  is clamped to `kMaxPuppetExtrap` (400 units, shared with `kMaxLead`), so a stall or
  an in-flight respawn can never predict half a lap.
- `mVelocityByPid` (contact velocity) is re-measured from the new per-frame displacement,
  not the old 33 ms jump: it is now a smooth step and stays a legal unit there.
- Provably safe because a puppet stays INERT (no physics, no collision writes, no
  `pl->velocity`): the deleted leash's failure had a local world to fight, this has not.
- Probe: `rawerr`/`lead` now compare against the EXTRAPOLATED estimate (`tx/tz`), not
  the raw packet. Consequence, expected and benign: a rise from the A2 baseline
  (~7.4 at 100 %) to about `8 / 0.75` ~ 10 units at the 75 % default, because the
  estimate now LEADS the packet. The old mid-interval excursion (14-27) is the number
  that must vanish, not this one.
- Self-check: `puppet predict ok` (`TestPuppetPredict` in tests/net_selfcheck.cpp)
  pins (1) exact constant-velocity behaviour per tick, (2) that the old 8/16 snapshot
  alternation stays in the drawn step while the B2 rate does not, (3) `kMaxPuppetExtrap`
  is a positive, live bound. Build: `BUILD+SELFCHECK OK`.

**Owner sweep to run next** (same classic_pair, --60hz, `--puppetdebug` on): 75 % for
~half the race, flip both instances to 100 %, finish. Then
`tools/netplay_follow_split.ps1`. What the numbers must show, or it is not fixed:

| field | B2 expectation vs A2 (100 %) |
|---|---|
| `rawerr` median (75 %) | ~10, not 4-7 - the estimate now leads the packet (see above) |
| `rawerr` MAX | <= ~12 at 100 %, no 14-27 excursion (that was the doubles) |
| `rawerr` max vs median | flat - a 2x-tick interval doubling was the bug |
| `[KartContact]` | agreement not worse than A2's 2-of-2 |
| eye (host) | owner's judgement: no more "putting him forward every tick" |

### B2b - the first B2 run's OWNER REPORT: host fixed, client newly rubber-banding

Verbatim: *"the rubber banding of the client (Luigi) is gone on the host machine,
but on the client the host (Mario) is rubberbanding. The acceleration seemed smooth
but the kart positions were sometimes off (did you remove the resetting of the kart?)"*

**The report was right and B2 was wrong for one reason.** `rawerr` was 0.0 for every
single row at follow=100 on both machines - a tautology, because with gain 1 the draw
lands on its own estimate in one tick. It could not see the bug. That number is
retired as a regression trigger; the honest instrument is the per-frame
**step size** of the drawn kart (`tools/netplay_step_jitter.ps1`, new):

| machine | follow | step median | p99 | max | CV | steps > 1.7x median |
|---|---|---|---|---|---|---|
| host draws Luigi | 75 | 3.0 | 12.0 | 12.2 | 76 % | 37 % |
| host draws Luigi | 100 | 6.0 | 12.2 | 14.6 | 62 % | 16 % |
| client draws Mario | 75 | 3.2 | 16.0 | 19.0 | 76 % | 36 % |
| client draws Mario | 100 | 4.0 | **23.0** | **24.0** | 81 % | 33 % |

A kart at constant speed must advance the same distance per frame; 24-unit steps on
a ~6-unit median are the pulse, and they are worse on the CLIENT exactly as reported.

**Root cause: the velocity was a snapshot-to-snapshot delta, i.e. TWO push_frames of
travel, not one.** `UpdatePuppets` runs before `pos` is flushed to the engine (the
draw pass copies it to `player.center` later in the frame), so at the next
`push_frame` the puppet's `pos` still holds the previous frame's value. Two arrivals
33 ms apart therefore differ by two logic ticks; divided by a one-tick `ticksAhead`
that extrapolation ran **2x**: the client drew Mario doubling, then catching up -
a rubber band, and one that only shows on the machine that RECEIVES the affected row.
Acceleration read smooth because the error grew with speed, not with input.

**Fix:** velocity is now the puppet's own draw rate, `pos - mPrevDrawPos` (our own
bookkeeping - the engine's zero-velocity integrator pass also writes `oldPos`, so
that field is not ours to trust). One frame of motion by definition: no lag, no
divisor, no snapshot counting. Clamp and correction gain unchanged.

Also retired: the `rawerr`-vs-extrapolate comparison introduced in B2. The probe's
`rawerr` is again **distance to the raw packet minus the draw's own elapsed-lag
allowance**, which is what the field always meant and is immune to the gain.

**Owner re-run:** same 75 % -> 100 % sweep. Pass: client `doubles` under ~20 % at
100 % and max step no worse than the host's ~15; the positions-off feel gone.
`[KartContact]` this run was 5 events each and agreed on 3 of 5 (ticks 1698/1709,
4397/4397, 4413/4417) - the two misses are the pre-existing pose disagreement
Phase C addresses, unchanged by B2.

### B2c - the band MOVED MACHINES on the re-run: the fix was still wrong (closed loop)

After B2b: *"now the client does no longer show the host as rubber banding but the
client is rubberbanding on the host machine again."* Swapping which machine shows it
is the signature of a defect that does not belong to either side: the trigger moves
with frame phase.

Step data (same tool): the new victim is the HOST drawing Luigi, worst at 100 %.

**Root cause of B2b: the velocity was read from the DRAWN position.** `v = pos -
prevDrawn` looks like "the rate of the draw", but the drawn pos is the OUTPUT of the
extrapolation: feeding it back makes v grow with the extrapolated distance, so the
kart races the estimate ahead and snaps back to the packet at every arrival. That is
a sawtooth at the packet frequency - rubber banding - and which machine shows it
depends on whose packet phase lands badly on that machine's frames. Pinned as item 3
in `TestPuppetPredict`.

**Correct form (B2c), no loop anywhere:**

```
V                      = (mTargetPos - mPrevTargetPos) / mArrivalGap      // per OUR logic tick
mArrivalGap            = logic ticks counted between two arrivals (measured, >= 1)
newTarget(now)         = rawArrival + V * mTicksSinceSnap                  // 0 on arrival
pl->pos               += (newTarget(now) - pl->pos) * followAlpha         // the slider = gain
```

The packet stream is driven by the owner's own simulation; the rate is taken from it,
in our measured frame units, and the drawn position never appears on the right-hand
side. This also settles the 1-or-2-frame gap the earlier attempt assumed away: the gap
is measured per packet, so a 2-frame delta cannot be read as 2x speed.

**Honest ceiling:** a puppet driven by discrete snapshots cannot be smoother than
"good rate estimate + bounded correction" - a step change in acceleration shows up
as one residual that the next packet corrects. Getting closer than that needs tick
stamps in the packet (B3/Phase 4), and it needs the pose to be in GAME units, which
the wire does not carry today (it is fix16 of the host's own coordinate frame).

**Third sweep criteria** (`tools/netplay_step_jitter.ps1` + `netplay_step_speed.ps1`):
`doubles` under ~20 % at 100 % on BOTH machines, max step within ~2x the median, and
speed-in-time (`netplay_step_speed.ps1` corr(step,dt)) no longer 0.00 - a properly
rate-driven draw tracks elapsed time. If one machine still pulses, the next step is
NOT another alpha tweak: it is `kStateIntervalMs` vs the sender's real frame time,
printed per machine.

## Phase A — measure (rig; build A0 first)

1. Launch [`netplay/classic_pair.bat`](../netplay/classic_pair.bat) (both instances
   already pass `--puppetdebug` and `--60hz`).
2. Drive ~90 s, note the **absolute wall-clock time** on flip, change
   Developer ▸ "Remote Kart Follow" from 75 to 100, drive ~90 s.
   `-SplitMMSS` compares against the log's `HH:MM:SS.mmm` prefix, so pass an absolute
   time-of-day (`12:34:56`), not `1:30` — the usage hint is misleading.
3. Check the pacing line in both logs: `netplay pacing: 30 fps x 2 -> 60 fps x 1` vs
   `pacing backed off: only N fps`. **This is the confound**: on one PC the back-off
   means arrivals are ~33 ms and alpha is the only lever on *this* rig; on two
   machines 16 ms is the honest target.
4. Score both instances:
   `powershell -File tools\netplay_pose_lag.ps1 -SplitMMSS <HH:MM:SS>`.
5. Baseline the contact agreement: pair `[KartContact]` lines by `tick=` from the two
   logs (`pairs agreed / events`), the out-of-sample check for phases B and C.
   Plan of record to beat: 2 of 38.
6. Re-verify neither instance's `config.yml` pins `gNetRemoteFollowAlphaPercent`
   (they persist between runs).

**Gate — what the numbers mean**

| config | cadence | rawerr while moving | conclusion |
|---|---|---|---|
| filter | ≈16 ms | ≫2 units | Phase B, alpha/lead is the lever |
| cadence | ≫16 ms, log says backed off | any | send/pacing path; verify on 2 machines before changing code |
| both | — | — | fix whichever half the split shows; record the other |

## Phase B — pose fix (only the lever Phase A names)

Start from Phase A's `rawerr` vs `lead` correlation; the probe already separates them.

- **If alpha:** make it time-based —
  `alpha_dt = 1 - powf(1 - alpha_33, dt / 33.33)` from `NowMs()`, the upgrade path
  already documented at [`NetPuppet.cpp:262`](../src/engine/network/NetPuppet.cpp:262).
  Removes the per-frame constant's halving when pacing oscillates 30↔60 fps. Pure
  math → one selfcheck pin, following the `PlaceAtHostRanks` precedent.
- **If the lead:** the existing lead is the raw delta of the last two snapshots ×
  `kLeadFactor`, aimed at "now" — but a snapshot is one interval old when it lands and
  the chase closes only `alpha` of the gap per frame. Correct the lead for that
  measured `rawerr`/`lead` ratio; keep `kMaxLead` as the teleport guard.
- Keep `gNetRemoteFollowAlphaPercent` as the single exposed knob; its PortMenu
  `DefaultValue` must equal the runtime default (the two-defaults bug class, Run 5d).
- Acceptance: `rawerr` median ≤ ~2 units and time-lag ≤ 1 tick while moving, on the
  loopback pair; strictly better contact agreement than Phase A; classic own-kart
  path and CS races untouched by construction.

## Phase C — shared kart-bump event (protocol v21)

The remaining "one screen only" bite is structural: each machine detects against its
own view and fires its own 0x8000 + sound. Share the event, never the pose.

1. **Wire**: new `ItemEvent::KartBump` reusing `EventPayload` (`slot` = emitter,
   `targetSlot` = other kart, `extra` = tick). No new packet type; the host relay and
   echo filters already exist. Protocol bump v21; both machines same build.
2. **Pure rule, testable**: "fire for pair (a,b) at tick T unless already fired for
   that pair this window" — a small header helper + `net_selfcheck` round-trip and
   dedupe pins (the `NormalizeRanks`/`PlaceAtHostRanks` precedent).
3. **Emit** next to `NetLogKartContact`, once per confirmed overlap per pair per
   window. The log throttle is diagnostic-only and must not silence the event.
4. **Receive**: my kart in the pair and not yet fired → set `0x8000` on my kart and
   play the bump sound once. **No position writes** — the invariant at
   [`race_logic.c:1153`](../src/racing/race_logic.c:1153) stands.
5. Gate: classic pair only; CS host/client and offline are byte-identical.
6. Acceptance: two deliberate bumps in a rig race — one `KartBump` fire per machine
   per contact, both screens show the bump visual and sound, `rawerr` for the pair
   unchanged (proves nothing moved).
7. `ponytail:` ceiling to mark in code: both machines *missing* the overlap cannot be
   repaired by an event (no referee); accepted.

### C - landed 2026-12-02 (protocol v21, `ItemEvent::KartBump`)

The "one screen only" bite is now shared, exactly as the plan designed it:

- **Wire**: `KartBump = 8` on the existing `EventPayload` (`slot` = emitter, `targetSlot` =
  the other kart, `extra` = emitter's tick). No new packet type; the host relay, the
  guest slot rewrite and the echo filters are all reused. `kProtocolVersion` 20 -> 21,
  so a v20 peer is rejected at the handshake instead of misparsing.
- **Emit**: in `NetLogKartContact`, at the point this machine has CONFIRMED an overlap
  and before any early return. Classic peers only (`!ClientServerRace()`, `!IsSoloTest`,
  state Racing) - a CS race resolves contact on the host alone and offline has nobody
  to tell.
- **Receive**: `ApplyRemoteItems`, before the item echo filters. Raises `effects |= 0x8000`
  and plays `func_800C9060(pid, 0x19008001U)` on every kart in the pair THIS machine
  drives. **No position write anywhere** - the invariant at `race_logic.c:1153` is
  untouched, and the self-check criteria "rawerr for the pair unchanged" holds by
  construction, not by testing.
- **Dedupe**: `KartBumpWindowOpen` in `NetProtocol.h`, keyed by sorted slot pair, 30-tick
  window, shared by emitter and receiver from one table. It doubles as the echo filter:
  a pair already reported or already applied is closed, so our own echo, a duplicate
  report, or both machines reporting (the normal case) cannot produce two animations
  or two sounds. Reset on `OnRaceStart`.
  `ponytail:` a pure window is a heuristic, not a contact identity - a grind longer
  than 30 ticks re-fires once. Accepted: the cost is one stray animation.
- **Self-check**: `TestKartBump` - wire round-trip, first-fire-always, no self-bump,
  no out-of-range slot, closed-inside/open-at window edge, unordered pair, wrap safety,
  and `kProtocolVersion >= 21`. Also caught a real bug before the first run (self-bump
  was not rejected after a refactor). Build: `BUILD+SELFCHECK OK`.

**Rig acceptance** (two deliberate bumps): one `KartBump` applied per machine per
contact and a bump visual + sound on BOTH screens, including the case where only one
machine saw the overlap. The `[KartContact]`-only diagnostic from A2 stays as-is.

### C - verified on the rig, 2026-12-02

Both machines on v21 (`KartBump=6` host, `7` client; `[KartContact]` 23 / 10). The
important half is the CONTACTS EACH MACHINE MISSED, now covered by the peer's report:

| log | what it proves |
|---|---|
| host applied `1+0` x6 | the host raised the bump on its own kart; three of those (ticks 2115, 2438, 1356) have no matching host `[KartContact]` at that tick - the CLIENT saw the overlap and the host did not |
| client applied `0+1` x4 | mirrored: those are contacts only the host's pose caught |
| client applied `1+3`, `1+5`, `1+7` | CPU-kart contacts reported by the host; the guest's own kart is bumped for each, which is what "he didn't react" was missing |
| no pair applied twice | the shared window held - 6 and 7 applications, zero duplicates, on a run with 33 total `[KartContact]` confirmations |

That is the fix doing its job, and it is invisible to the eye by design: the event adds
a reaction, it does not move a kart.

### B2c - verified on the same run (the CPU karts are the control group)

`netplay_step_jitter.ps1`, follow 100 % on every slot. Slots 2-7 are locally simulated
CPUs, i.e. what a perfect draw looks like on this rig; slot 0/1 are the network puppets:

| kart | step median | p99 | max | CV | doubles |
|---|---|---|---|---|---|
| host draws guest (slot 1) | 6.1 | 22.0 | 23.0 | 63 % | 16 % |
| client draws host (slot 0) | 6.0 | 12.0 | 24.0 | 48 % | 8 % |
| client, CPU slots 2-7 | 7.8-11.0 | 11.4-13.0 | 12.4-13.0 | 22-34 % | **0 %** |

Read it as a ratio, not an absolute: the puppets are at 16 % / 8 % against a floor of
0 %, where the B2 run measured 31 % / 33 % and the A2 peak was 27.9 units on a 6-unit
median. The mechanical pulse is gone; what is left is the residual of a rate estimate
that is one packet old, which is the stated ceiling of this approach.

### B3 - the predictor is retired (supersedes B2/B2b/B2c)

The `[KartBump]` build was re-run and the owner reported the same rubber band on the
client screen. The re-measure confirmed it and, critically, showed the predictor is
**condition-sensitive, not approximately right**: client doubles went 8 % -> **23 %**
with no code change, max step 23.0 units on a 5.4 median, on clean 33/34 ms frame
times with `corr(step,dt) ≈ 0.0`. A mechanism whose error changes with the day is not
a mechanism we can tune.

Three predictors, one symptom each:

| attempt | result |
|---|---|
| snapshot + last delta | 8/16-unit quantization replayed verbatim (A2) |
| delta / 1 tick | always 2x ("client sees Mario doubling, then catching up") |
| delta / measured gap (B2c) | smaller pulse, still a step per arrival, 8-33 % doubles |

**B3 removes the class instead of tuning it**: no velocity estimate, no extrapolation,
nothing read back from the drawn position. The peer karts are rendered one packet
interval IN THE PAST, interpolated between the two most recent arrivals by their
ARRIVAL times. Each interval is a straight line as long as packets keep up, so there
is nothing left that can pulse - the defect is gone by construction, not by choice
of gain. The cost is a constant, identical lag on every remote kart on both machines,
which is a fair trade for removing a defect the eye has now punished us for four times.

Residual, stated plainly: a late packet stretches one interval and the interpolation
slows for those frames - a bounded buffer wobble, not a pulse. The fix if it matters
is a deeper buffer, never a predictor again. The self-check pins the interpolator at
the three points that matter (arrival = continuous, mid-interval = exactly half way,
stall = clamp and hold) plus the impossible-negative guard.

### B3 - verified on the rig, 2026-12-02

**Owner, verbatim: "looks good to me now, at least no rubber banding ... it is playable."**

The tail is what the eye reads as rubber banding, and the tail collapsed:

| | B2c | **B3** | change |
|---|---|---|---|
| host p99 / max | 22.0 / 23.0 | **12.0 / 16.2** | -45 % / -30 % |
| client p99 / max | 22.0 / 23.1 | **12.4 / 14.8** | -44 % / -36 % |
| `corr(step,dt)` | -0.02 / 0.09 | -0.01 / 0.01 | still no rate-tracking error |

**Launcher pin removed, 2026-12-02.** Owner report: the "Netplay Race Framerate"
checkbox had to be re-ticked on every launch. The cvar WAS persisted
(`Game.cpp:1158` does `CVarSetInteger` + `CVarSave`, and `PortMenu.cpp:304` registers
the widget); the cause was the launcher: `host_classic.bat` and `client_classic.bat`
passed `--no60hz`, which rewrote the cvar to 0 and saved it on every start. That pin
existed because the pair doubled as a SINGLE-PC pair; the owner plays two real
machines, where its premise does not hold. All four bats now pass `--60hz`, so the
launcher agrees with the menu instead of overwriting it. Lesson: a test harness that
pins a player-facing setting must not be the thing that decides it.

**CORRECTION, 2026-12-02: the "bomb" is vanilla versus-mode content, not a netplay
artifact.** Owner pushed back - "you have to understand the whole network feature is
new. it is based on versus. i never saw that bomb on n64" - and the owner is right
about both halves. Three facts:
- Netplay forces versus: [`NetPuppet.cpp:1825`](../src/engine/network/NetPuppet.cpp:1825)
  sets `gModeSelection = VERSUS` before entering the race scene.
- Versus is the only mode that spawns bomb karts: every track has
  `if (gModeSelection == VERSUS) SpawnActor<OBombKart>(...)` - e.g.
  [`MarioRaceway.cpp:170`](../src/engine/tracks/MarioRaceway.cpp:170) spawns 5 circling
  + 2 stationary ones.
- They patrol by design: [`BombKart.cpp:180`](../src/engine/objects/BombKart.cpp:180)
  `COUNTERCLOCKWISE`/`CLOCKWISE` place the kart at
  `waypoint->x + cos(circleTimer) * 25` around a track waypoint, incrementing
  `circleTimer` every tick - literally "a bomb patrolling on that line".

So the owner never saw it on N64 because they never played *versus* there; netplay is
the first mode in this build that reaches versus-mode track content. Nothing to fix.

Two things that DO differ from N64 and should be ruled out before blaming netplay:
- Port-only cvar `gAllBombKartsChase` ([`PortMenu.cpp:472`](../src/port/ui/PortMenu.cpp:472),
  "All Bomb Karts in Chase Mode ... These karts will chase you!!!",
  [`RaceManager.cpp:110`](../src/engine/RaceManager.cpp:110)) overrides `Behaviour` to
  `CHASE` for every bomb kart. If that checkbox is ticked, circling karts become
  pursuers - that one *is* new behaviour, not N64.
- [`BombKart.cpp:159`](../src/engine/objects/BombKart.cpp:159) explodes on any
  `gPlayers[i]` within 25 units, puppets included, and puppet positions are ~1 frame
  buffered behind the owner's - so a bomb can trip on the peer's screen where the
  owner's kart did not touch it. Small, expected, and not the reported symptom.

**What I got wrong in the previous note (kept for the record):** I attributed the
"s" to puppets driving through live item boxes (`actors.c:2196` exemption). That guard
is real, but it would make boxes *persist* on peers' screens, never *disappear*, so it
cannot explain "the line gets removed". Item boxes themselves stay per-machine
(`plans/item-replication.md`), and sharing their state would need a pickup protocol
plus shared RNG - still backlog, still not touched here.

**Checked in the owner's actual configs (2026-12-02):** `netplay/host/spaghettify.cfg.json`
and `netplay/client/spaghettify.cfg.json` both have `"gNetNetplay60Hz": 1` (proves the
launcher flip sticks across launches) and contain NO `gAllBombKartsChase` key - it sits at
its default, off. So the karts the owner saw were genuine vanilla versus-mode circling.

**Fix (2026-12-02, owner request: "can you remove the bomb in grandprix? rather have item
boxes there"):** netplay forces `VERSUS`, so every netplay GP inherited versus-mode track
content - bomb karts - that offline GP never had. Rather than editing the `VERSUS` block
in all 16 tracks, [`RaceManager.cpp`](../src/engine/RaceManager.cpp:110) drops every
`OBombKart` from `GetWorld()->Objects` in `PostInit()` when
`NetplaySessionActive() && NetSession::GpActive()`. That hook is the right one because
[`Game.cpp:394-396`](../src/port/Game.cpp:394) runs PreInit -> BeginPlay (which is where
the tracks spawn the bombs, e.g. [`MarioRaceway.cpp:170`](../src/engine/tracks/MarioRaceway.cpp:170))
-> PostInit, all before the first tick, so nothing has moved yet and the karts are gone for
the whole race. Item boxes are untouched - they are spawned by `spawn_all_item_boxes` in
the same `BeginPlay`, and every track still has its box line.
Scope: netplay GP only. Offline versus keeps its N64 bomb karts, and a netplay *vs*
session (if ever exposed) would too, since it is not GP. `build_check.bat` ->
`BUILD+SELFCHECK OK`.

**Regression found by the owner, 2026-12-02 (same day, after the B3 run):** the
"Netplay Race Framerate" option (`gNetNetplay60Hz`) halved the packet interval and the
rubber band CAME BACK on the host. Fixed once by deriving the span from the measured
interval - but that fix was wrong in a subtle way, and the owner reopened it the same
evening: "sorry to go back there, but why is the host still rubber banding on the
client machine?"

**B3b, the real cause (2026-12-02, after the fix above).** The frame count cannot
measure the wire. Packets are paced by the SENDER's frame base; the receiver renders on
ITS own. On this rig the client renders at ~16 ms while the host sends every ~33 ms
(the client log's `age` column alternates `0 ms / 33 ms` while frames land every 33 ms),
so the arrival gap IN FRAMES alternates 2, 1, 2, 1 for a perfectly even wire. B3 divided
by the PREVIOUS frame gap, so every time that was 1 the span was half-length and the
buffer expired after a single frame. The client log shows it directly: the puppet's
drawn x steps `16, 0, 8, 7, 14, 0, ...` - a freeze, then a jump. That is the rubber band.

Fix: keep B3's law, but measure the span in **milliseconds** - the wire's own unit, which
the sender's frame rate does not touch. `mIntervalMs` is latched from the measured gap
at each arrival; `mArrivalMs` is when it landed, and
`t = clamp((now - arrival) / interval)`. Frame-counted fields stay for the per-tick-rate
and eager-arrival guards only. The self-check pins the exact 33 ms / 16 ms case that
alternated, and pins the old frame law as the one that clamps (fails).

Lesson to keep, and it cost a whole evening: "frame-based instead of milliseconds" is
the right instinct ONLY when both ends share a frame base. Across two machines at two
frame rates it is the bug itself. Measure the wire in the wire's units.

**The `1, 1, 2` rhythm was NOT structural - it was this bug.** The earlier note here
claimed the alternation was inherent ("when two packets are one frame apart the interval
has to be traversed in a single frame"). That was wrong: with a millisecond span the
drawn steps are `1` to `3` units with **no zeros at all**, and no interval has to be
traversed faster than the renderer can. What made the rhythm look structural was the
frame-counted span expiring early on a renderer that does not share the sender's frame
base. Do not treat it as a floor.

**Confirmed on the rig, new build, 2026-12-03 00:36 (owner: "i think that worked, still
some offset by the karts, but i think that is as best as it gets"):** client `PuppetDbg`
over a full lap shows drawn x steps of `+2, +3, +2, +2, +2, +3...` - minimum `+1`, **zero
freeze frames**, against the broken run's alternating `0` steps. `err` 1-3 units,
`rawerr` 1.4-2.7 units. Both numbers are about one interval of travel at the speeds
logged, which is exactly the buffer and nothing more.

**Accepted, with the ceiling named:** the residual offset the owner describes is the
price of the buffer, and it is not removable - you cannot know a remote kart's position
at time t before its packet for time t arrives. The upgrade path, if it is ever felt, is
a **two-interval buffer** (traverse each interval across two render frames): it smooths
the `+1..+3` jitter at the cost of another ~33 ms of lag on every remote kart. Not worth
doing. Do not reinstate a predictor - it cannot remove this offset either, it only
converts it into a pulse the eye notices sooner.

**Owner verdict on B2c, verbatim: "this looks fine to me, it also looked kinda fine before."**
Recorded as the honest result: B2c removed a defect the eye was not reliably able to
distinguish from the residual. It is kept because the step data and the closed-loop
argument are unambiguous, not because it is felt.

## Phase D — verify and record

1. `build_check.bat` → `BUILD+SELFCHECK OK` after B and after C.
2. One rig race per phase; two-machine LAN pass at the end if the rig allows. Expect
   one-PC back-off — that is not a two-machine condition and must not be read as one.
3. Append the numbers + decision to `plans/netcode-architecture.md` §5/6 and to
   `client-server-plan.md` "Still open", so the next reader does not re-run Run 12/13.
4. Any new cvar: PortMenu widget + matching `DefaultValue`, and pinned symmetrically
   in both bats of the pair (the third-time stale-checkbox lesson from
   [`netplay/README.txt`](../netplay/README.txt)).

```mermaid
flowchart LR
  A[Phase A: rig race + scorer] --> G{cadence vs rawerr}
  G -->|filter| B1[time-based alpha]
  G -->|lead| B2[corrected dead reckoning]
  G -->|pacing| P[verify on 2 machines first]
  B1 --> C[shared KartBump event v21]
  B2 --> C
  C --> D[verify matrix + record]
```
