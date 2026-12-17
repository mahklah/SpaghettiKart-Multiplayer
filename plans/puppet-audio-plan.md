# Network puppet audio: plan (engine sounds first, small steps)

## Bugs from owner rig test 2026-12-16 (S6b FAILED)

### B1: all karts' engines full volume, no doppler, no distance drop-out (all CPUs + puppet)
- **Complaint:** with all CPUs, every engine is audible "like it's my engine": no MK64
  doppler pitch shift and no volume drop as CPUs move away. Same for the puppet
  (P2 Luigi). Vanilla 1P has both.
- **Cause:** S4's `func_800C8CCC` net loop ran the *human-player* engine machinery
  (`func_800C5D04` -> `func_800C94A4` rev voice, `func_800C5E38` -> idle voice,
  skid selector) for pids 1..7. In vanilla those functions run only for the
  local human players: `for (var_s0 = 0; var_s0 < D_800EA1C0 + 1; var_s0++)`,
  and `D_800EA1C0 + 1` IS the human count (1P -> pid 0, 2P -> pids 0-1, ...).
  Those voices play from `&D_800E9F7C[pid].pos`, which nothing in the codebase
  ever writes (stays {0,0,0}), so `func_800C4888` distance = 0 -> volume 1.0
  forever, no attenuation, and no doppler (direct `play_sound` voices have no
  D_8018EFD8 entry). CPU karts' real engine voice comes from `func_800C9A88`
  (bank 3, registered via `func_800C1C88` with `gPlayers[pid].pos`/`velocity`,
  so vanilla already dopplers + attenuates it). My S4 loop over-served the
  human voice (rev/idle) to every CPU/puppet, which is the "their engine is my
  engine" sound.
- **Attempts:**
  1. Revert the S4 net loop in `func_800C8CCC` (and its new includes), relying
     on vanilla's bank-3 engine voice started per kart by `func_80027DA8` ->
     `func_800C9A88` with real position/velocity pointers.
- **Fix:** reverted the S4 net loop + its two new includes in `src/audio/external.c`
  (commit-able diff now); `build_check.bat` -> `BUILD+SELFCHECK OK`. Vanilla
  `D_800EA1C0 + 1` human voice scope restored; CPU/puppet bank-3 engine voices
  (started by `func_80027DA8` -> `func_800C9A88` with real pos/velocity/unk_098
  pointers) are no longer drowned by the per-character human voices.
- status: fixed, verified (owner re-test 2026-12-17: "own sound seems fixed, i can hear
  other karts"; logs 01:36:18-01:38:43 confirm v24 fields live)

### B2: brake sound missing for puppet and CPU (and human?)
- **Complaint:** doing back-and-forth (braking), no brake sound came from the
  puppet or anyone.
- **Cause:** same S4 loop as B1. `func_800C683C` plays bank-1 skid voices for
  every pid the state machine (`func_800C70A8`) covers, but 1P mode grants bank 1
  only two voices (`D_800EA188[0][1] == 2`). With S4 running `func_800C70A8` +
  `func_800C683C` for pids 1..7, CPU/puppet karts (whose `D_800E9E54` / mirrored
  DRIFTING state sit in "held skid" states) occupied both bank-1 channels
  permanently, so the local human's own squeal could never allocate a slot
  ("not from the puppet or anyone"). "Held skid" = soundStatus 1, stays until
  state changes; a CPU cornering never leaves state 1.
- **Attempts:**
  1. Covered by the B1 revert of the S4 net loop in `src/audio/external.c`.
- **Fix:** same revert as B1; `build_check.bat` -> `BUILD+SELFCHECK OK`.
- status: fixed, verified (owner re-test 2026-12-17 own sound fixed)

### B3: spinout sound (B+A+turn) not audible for any player / first-person view
- **Complaint:** pressing brake+accelerate and turning left/right produces no
  spinout/tyre-squeal sound, neither on another kart nor in first-person view.
- **Cause:** same S4 loop as B1/B2: bank-1 voice starvation by the non-human pids
  running the skid state machine. With 1P's two bank-1 voices held by CPU/puppet
  held-skid sounds, pid 0's own state change (3 brake / 0x12 spinout / 0x13
  burn-out) had no free channel. Vanilla only ever ran this machine for the
  human count (`D_800EA1C0 + 1`), so re-running it for non-human karts broke the
  human's own sound as well.
- **Attempts:**
  1. Covered by the B1 revert (restores vanilla `D_800EA1C0 + 1` human scope).
- **Fix:** same revert as B1; `build_check.bat` -> `BUILD+SELFCHECK OK`.
- status: fixed, verified (owner re-test 2026-12-17 own sound fixed)

### B4 (check): per-pid sound state updates may need surfaceType mirror etc.
- **Complaint:** (derived from the above) — not filed by owner yet.
- status: open

### Log verdict — rig run 2026-12-17 01:36-01:38 (host 1858 KB, client 1677 KB)

- **Session:** host port 23516, Peer 1 connected 01:36:24, "Grand Prix started" /
  "Race started" 01:36:31; both machines ran the same track, client disconnected
  01:38:43 (`SendBye reason='left the game'`, host lost -> main menu). No `[error]`
  lines in either log; no audio/miniaudio errors.
- **v24 confirmed live on both machines:** puppet `p1 type=8010`
  (PLAYER_EXISTS | PLAYER_UNKNOWN_0x10 = engine started once at start sequence
  end). `p1 kartProps=0020` (THROTTLE) while driving, `0000` at rest - the
  flags2 bit1 mirror arrived over the wire. Client own p0 `kartProps=0022/0024`
  (THROTTLE + steering bits) matches its local movement path; client puppet p1
  goes `0000` -> `0020` at 01:36:55 when it accelerates.
- **Speed/pose parity:** host p1 and client p0 both read speed 2.2 -> 4.7 -> 5.8
  at 01:37:11/13/15, positions within ~11 units (interp lag). `PuppetDbg`
  rawerr/err ~0, follow 75, onframe/draw 1 at the end; `RankDiag` arrays agree.
- **Bump relay symmetric:** client `KartContact tick=3508` -> host `KartBump
  applied (slots 1+0, emit tick 3508)`; host contacts ticks 7139..7844 -> client
  `KartBump applied` at those same emit ticks. Both directions relayed.
- **Observation (not audio, pre-existing):** both machines fist set "netplay
  pacing FIXED: 60 fps x 2 ticks -> 60 logic steps/s" then "pacing fallback
  after ~1.08 s: only 30 fps achieved -> 30 fps x 2 ticks (still 60 logic
  steps/s)". So the pause-free pace invariant held (60 logic steps/s both) but
  rendering fell to 30 fps on both - a perf observation, not audio.
- **Verdict:** B1/B2/B3 resolved; v24 audio wire works; remaining ceilings
  unchanged (movement-path chirps, puppet tyre surfaceType, 1P 2-voice bank).

---

# Network puppet audio: plan (engine sounds first, small steps)

Status: plan written 2026-12-16 before any audio code change. Previous commit
`849c64068` is the culling patch; audio work starts clean after it.

## Goal

Make a net-race puppet kart produce the same continuous engine sound and the
same CPU-style one-shot sounds as a locally simulated CPU kart, without touching
the local human kart's audio or offline races.

## What the code already proves

1. **Net races are forced to 1-player audio scope.**
   - `NetPuppet.cpp:1903-1906` forces `gModeSelection = VERSUS`,
     `gScreenModeSelection = SCREEN_MODE_1P`, `gPlayerCountSelection1 = 1`.
   - `setup_race()` (`code_800029B0.c:276`) calls
     `func_800CA008(gPlayerCountSelection1 - 1, ...)`.
   - `func_800C2A2C` case 15 (`external.c:931-935`) decodes that command into
     `D_800EA1C0 = subArgs`, i.e. **`D_800EA1C0 == 0` in every net race**.
   - `func_800C8CCC()` (`external.c:2891-2916`) runs the per-kart engine/skid
     state updates only for `pid < D_800EA1C0 + 1`. In a net race that is pid 0
     only; pids 1..7 (puppets and host-side AI fillers) never get
     `func_800C5D04`, `func_800C6108`, `func_800C64A0`, `func_800C6758`,
     `func_800C683C`, `func_800C70A8`, `func_800C847C`, `func_800C86D8`, nor
     `func_800C8770`/`func_800C8C7C` in VERSUS.

2. **Puppets never write the engine-sound input.** Engine pitch comes from
   `player->unk_098`:
   - `func_80027DA8` (`player_controller.c:221-241`) starts the once-per-kart
     engine sound path and marks `PLAYER_UNKNOWN_0x10`.
   - `func_800C9A88` (`external.c:3164-3216`) starts the bank-3 engine sound
     (`characterId + SOUND_ARG_LOAD(0x31, 0x02, 0x80, 0x00)`) and passes
     `&gPlayers[playerId].unk_098` as the doppler multiplier input.
   - `func_800C1E2C` (`external.c:435-470`) scales the engine sound pitch from
     that value every frame; `unk_098 == 0` keeps a puppet's engine stuck at the
     base/doppler pitch while a CPU kart's `unk_098` rises with speed.
   - `unk_098` is written by movement-path code only (`player_controller.c:3392`,
     `:3451`, `:3462`, `:2655`, `:2661`, `:2666-2692`) - exactly the path a
     puppet skips.
   - Owner's host log proof (`netplay/host/logs/Spaghetti Kart.log`, 13:12):
     puppet `p1 type=8010` (EXISTS | PLAYER_UNKNOWN_0x10, so the start ran) had
     `kartProps=0000` even at `speed=5.3`, while CPU filler `p2 type=9010`
     showed `kartProps=0020` (THROTTLE set).

3. **Puppets never tick the CPU sound debounce counters.** `D_80163398` and
   `D_801633B0` are ticked only in `update_player_timer_sound`
   (`code_80005FD0.c:1585-1607`), which is only called under
   `if (player->type & PLAYER_CPU)` (`code_80005FD0.c:1684-1692`). Puppets have
   neither `PLAYER_CPU` nor `PLAYER_HUMAN`, so `play_cpu_sound_effect` always
   fails its `>= 0xB` gate.

4. **Some CPU sound gates are flag-exact.** `trigger_squish` (`effects.c:690-720`)
   calls `play_cpu_sound_effect` only when `PLAYER_CPU` is set (`:716`).
   `func_8008C528`/`trigger_high_tumble`/`trigger_vertical_tumble` already send
   non-humans down `play_cpu_sound_effect`, so once the counters tick they work
   for puppets.

5. **Known ceilings to keep honest in every step.**
   - Movement-path one-shot chirps (hop `player_controller.c:4302`, mini-turbo
     `func_800C9250`, boost chirp `player_controller.c:865`) need event
     replication; they are not fixed by state mirroring.
   - Tyre `surfaceType` is not on the wire; puppet skid sound would fall back to
     the default surface until a surface byte is added.
   - Bank budgets in 1P mode: `D_800EA188[0][3] == 2` (bank 3, CPU engine) and
     `D_800EA188[0][1] == 2` (bank 1); the bank scheduler keeps the two
     highest-priority/nearest engine voices, not all 8 at equal loudness.

## S4 notes (what was actually built, then reverted by B1)

- ~~`external.c` includes `racing/race_logic.h` and `main.h`; `func_800C8CCC`
  gets a second loop over `D_800EA1C0 + 1 .. NUM_PLAYERS - 1` calling
  `func_800C5D04/5E38/6108/64A0/6758/683C/70A8/86D8`.~~ **Reverted 2026-12-17
  (B1):** that loop is the *human-player* engine/skid machinery (`D_800EA1C0 + 1`
  = human count); running it for pids 1..7 made every CPU/puppet engine sound
  like the local player's engine at full volume (source position
  `D_800E9F7C[pid].pos` stays {0,0,0} -> distance 0), and the bank-1 skid voices
  it started starved the human's own brake/spinout sounds (B2/B3).
  `func_800C8CCC` is back to vanilla (comment explains why). CPU kart engine
  voices come from `func_800C9A88` (bank 3, positional).

## Implementation order (small subtasks, engine first)

- [x] **S1 - puppet engine pitch input (wire v24 field `enginePitch`).**
  First attempt recomputed `unk_098 = speed^2/25` locally, but that is the wrong
  scale: `player->speed` is displacement ~0..9 while the audio engine reads a
  `currentSpeed²/25` value up to ~4096 (150cc top speed `320²/25`). Fixed by
  mirroring the consumer-read field directly: `StatePayload.enginePitch` (u16,
  clamped) emitted from `pl->unk_098` in `SnapshotKart` (`NetPuppet.cpp:719`),
  stored in `mTargetEngine` (`NetPuppet.h:222`), and copied straight onto
  `pl->unk_098` every frame in `UpdatePuppets` (`NetPuppet.cpp` after
  `pl->currentSpeed = pl->speed`). Self-check asserts `s2.enginePitch == 4096`.
  Build green.

- [x] **S2 - THROTTLE mirror for engine start/idle parity (wire v24).**
  `SnapshotKart` sets `flags2` bit1 from `pl->kartProps & THROTTLE`; receive
  applies it to `pl->kartProps` (`NetPuppet.cpp`, snapshot block). Protocol
  bumped 23 -> 24 with asserts. Build green. Used by `func_800C5D04`
  (`external.c:1885-1911`) and the idle branch of `func_800C6108` (`:1962-2024`).

- [x] **S3 - one-time engine start parity check.** Verified from the owner's host
  log: puppet `p1 type` went `A000` -> `8010` (PLAYER_EXISTS | PLAYER_UNKNOWN_0x10)
  after `PLAYER_START_SEQUENCE` cleared, meaning `func_80027DA8` ran
  `func_800C9A88` once as designed. No duplicate start observed; no
  `PLAYER_UNKNOWN_0x10` clearing added.

- ~~**S4 - per-kart engine/skid update loop for net races.**~~ **REVERTED
  2026-12-17 (B1/B2/B3).** Extending the human engine/skid machinery to pids
  1..7 produced full-volume, non-dopplering engines and starved bank-1 skid
  voices (human brake/spinout went silent). `func_800C8CCC` is back to vanilla;
  the revert is the B1-B3 fix. Build green.

- [x] **S5 - puppet CPU impact sounds.** Done: `update_player`
  (`code_80005FD0.c`, after the PLAYER_EXISTS check) ticks `D_80163398`/`D_801633B0`
  for `NetIsPuppetPlayer(playerId)`; `trigger_squish` (`effects.c:716`) now calls
  `play_cpu_sound_effect` for `PLAYER_CPU || NetIsPuppetPlayer(arg1)`.
  Build green.

- [x] **S6 - build check and code review.** `build_check.bat` ->
  `BUILD+SELFCHECK OK` after every step (final build green). THROTTLE is
  re-asserted every frame from the last snapshot's `flags2` in the follow
  block so the movement path cannot clear it between snapshots. Audio code work
  is complete.

- [ ] **S6b - GUI rig verification (owner, remaining).**
  Classic pair or solo ghost: engine pitch tracks speed, THROTTLE drops/picks
  up engine voice, skid sound appears on drift, impact/tumble/squish sounds
  match CPU fillers, local human sound unchanged, no duplicate finish music.
  Known ceilings: movement-path one-shot chirps (hop/mini-turbo/boost) need
  event replication; puppet tyre `surfaceType` is not on the wire (skid falls
  back to default); 1P bank3 engine budget is 2 voices (D_800EA188[0][3]).

## Changed files (uncommitted, per the no-auto-commit rule)

- `src/engine/network/NetProtocol.h` - protocol v24; `StatePayload.enginePitch`
  (u16) + `flags2` bit1 doc; Write/Read.
- `src/engine/network/NetPuppet.h` - `mTargetEngine[]`.
- `src/engine/network/NetPuppet.cpp` - `SnapshotKart` emits enginePitch +
  THROTTLE bit; receive stores `mTargetEngine`; `UpdatePuppets` copies
  `unk_098` and re-asserts THROTTLE every frame from `mPrevFlags2`.
- `src/audio/external.c` - S4 net loop reverted (B1-B3 fix): `func_800C8CCC`
  back to vanilla human scope, with a comment explaining why the extension is
  wrong (human voice machinery vs positional bank-3 engine voice).
- `src/code_80005FD0.c` - `update_player` ticks `D_80163398`/`D_801633B0` for
  `NetIsPuppetPlayer`.
- `src/effects.c` - include `racing/race_logic.h`; `trigger_squish` allows
  `NetIsPuppetPlayer` into `play_cpu_sound_effect`.
- `tests/net_selfcheck.cpp` - v24 asserts (enginePitch round-trip, flags2
  THROTTLE bit, `kProtocolVersion >= 24`).
- `plans/puppet-audio-plan.md` - this plan.
