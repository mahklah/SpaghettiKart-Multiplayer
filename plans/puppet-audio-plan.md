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

### Log verdict - rig run 2026-12-17 19:05-19:06 (gNetAudioDebug=1 on both machines)

- Host 8393 `[AudioDbg]` lines, client 6079. No `[error]` lines. Host 19:05:17
  hosting, Peer 1 joined 19:05:22, GP/race started 19:05:29, client Bye
  19:06:23; same 30 fps x 2 ticks pacing fallback on both as before.
- **B4 (puppet engine voice) CONFIRMED FIXED on the wire:**
  - `bank3 start pid=1 PUPPET ch=0 char=1 unk098=0.0 bits=31028001`
    (host, 19:05:34.812) and client `bank3 start pid=1 PUPPET ch=0 char=0 ...`
    (host's kart as Mario) - both machines start the positional bank-3 engine
    voice for the remote kart once at green light.
  - Host doppler for the puppet: `ent=2 pid=1 PUPPET dist=50.0 -> 116 -> 553`,
    `pitch=0.351` when `unk098=1.4` rising to `1.562` at `unk098=1901` - the
    v24 enginePitch mirror arrives and the engine pitch tracks the owner's
    speed. Range line follows the distance: `dist=62.4 vol=0.909` ->
    `dist=553.2 vol=0.342` (MK64 distance fade restored).
  - Client puppet p1 (`char=0` = host's kart) shows the same doppler/range.
  - No "bank3 FAILED ... doppler pool full" lines (pool has room for 7 CPU
    voices + puppet = 8 entries of 50).
- **Human voices stay human-only:** `rev pid=0 HOST`, `idle pid=0 HOST` only;
  no rev/idle for puppets or CPUs (B1/B2/B3 revert holds).
- **skid state machine** emits human-only lines: host states 0->1 drift,
  0->3 brake, 0->19 (A+B) burnout, 0->12 (0x12) spinout, 12->10, 10->11, ...
  No skid lines for non-human pids (the B1 revert stands).

### B5: "couldn't turn off the music" (Main Music Volume 0 still plays)
- **Complaint:** owner set the music volume to off in the Audio settings, but the
  race music kept playing.
- **Cause (from 19:05 rig logs/config, 2026-12-17 22:xx):** the race music is the
  N64 synth sequence (`play_sequence` -> `func_800C3448(arg0 | 0x10000)`; no
  HMAS sequence is registered: `sound/sequences/*` has no ogg/wav file, so
  `HMAS_IsIDRegistered` is false and the HMAS_SetVolume calls are inert). The
  synth volume comes from `D_801930D0[SEQ_PLAYER_LEVEL].unk_00E[0]`. Even though
  both instance configs read `"gMainMusicVolume": 0.0`, music stays full
  because:
  1. `func_800CA008` (`external.c:3413-3415`, called by `setup_race`) hardcodes
     `func_800C36C4(0, 0, 0x7F, 1)` -> music volume byte 127 (full);
  2. its queued 0xF0000000 command runs `func_800C5C40` -> `func_800C3F70`
     (`external.c:1309-1330`) which resets every `unk_00E` to 0x7F, clobbering
     any volume set before the race;
  3. the Audio widget "Main Music Volume" (`PortMenu.cpp:195-201`) has no
     callback, so dragging the slider never calls
     `audio_set_player_volume(SEQ_PLAYER_LEVEL, v)`; only the one-shot read in
     `audio_init()` (`load.c:810`) copied it at boot, and step 1+2 overwrite
     that at every race setup.
- **Attempts:**
  1. STEP 1 fix applied:
     - `external.c`: new static `AudioMusicVolumeByte()` (clamps `gMainMusicVolume`
       0..1 -> 0..127). `func_800CA008` player 0 and `func_800C3F70`'s
       `unk_00E[0]` (when `var_v0 == SEQ_PLAYER_LEVEL`) use it instead of 0x7F.
     - `PortMenu.cpp`: Main Music Volume slider gets a `.Callback` calling
       `audio_set_player_volume(SEQ_PLAYER_LEVEL, CVarGetFloat("gMainMusicVolume",1.0f))`
       so dragging applies live.
     - `build_check.bat` -> `BUILD+SELFCHECK OK`.
- **Attempts:**
  2. Owner re-test 2026-12-17 22:5x: "music is still there, it comes from the track
     music". Found the missing clobber: `start_race` -> `func_8028EC98` ->
     `func_800029B0` (`code_800029B0.c:175`) calls `update_music_volume(127)` on
     every race start - and that function (`:169`, added by commit `7eb925d35`
     "Fixed L button volume") did `CVarSetFloat("gMainMusicVolume", target/127)`,
     i.e. it WROTE 1.0 BACK into the user's slider CVar and set the synth player
     to 1.0, so the track music restarted at full and the slider's 0.0 was gone.
     Fix: removed the CVar write; the L-button target now scales by the slider:
     `volume = target/127 * CVarGetFloat("gMainMusicVolume", 1.0f)`. Also verified
     the remaining `func_800C36C4` sites only touch channel index 1 (sound
     effects / item banners) or are gated by `D_800EA108`, not the music byte.
     Build green (`BUILD+SELFCHECK OK`).
- **Fix:** above (4 spots total: external.c helper + 2 call sites, PortMenu
  callback, `code_800029B0.c` stop-writing the CVar).
- status: fixed, verified (owner re-test 2026-12-18 00:08: "the music is off
  now, thank you"; config after the run still `"gMainMusicVolume": 0.0` on both
  instances - race start/L no longer overwrite it).

- Note (sibling defect, not fixed here): the Environment/SFX sliders hit the
  same `func_800C3F70` 0x7F reset and also lack live callbacks - left alone
  because the owner asked for music only.

### B6: brake/burnout sounds quiet (A+B or B, skid states 3 / 19, bits 0100F908 / 0100F822)
- **Complaint:** "the burnout wasn't that audible" then (owner re-test 00:08):
  "the tire squeal is not that important, i don't think the original game even
  had it. the braking sounds are there, but very low, i think it is ok".
- **Cause (from the 00:08 host log):** not a netplay defect. The brake voice
  (`0100F908`, skid state 3) plays with a speed-scaled volume:
  `func_800C64A0` case 3 -> `D_800E9EF4 = (speed / 5.0f) + 0.2f` (clamped 1.0),
  `func_800C6758` case 3 -> `D_800E9F14 = (speed / 9.0f) + 0.6f` (clamped
  1.0). Observed host brake range lines (229): vol min 0.200 max 1.000 avg
  0.622, freq min 0.600 max 1.144 avg 0.841; 15 status=2 bursts, 12 skid
  0->3 transitions. So braking at low speed is 0.2-0.4 by vanilla design
  (speed 1 -> 0.4, speed 4 -> 1.0). The A+B burnout voice (`0100F822`, skid
  state 19) reaches the mixer at vol 1.000 freq 1.000 (`bank=0 snd=4 ch=2
  pid=0 HOST`, 00:08:59.428, 00:09:01.661, 00:09:05.195, 00:09:33.428,
  00:09:43.495), 5 bursts / 5 skid transitions 0->19.
  Spinout state 18 (`0100F81D`) showed 0 range lines this run: its 0->12
  transitions go straight to state 10/1 too fast for the allocator to reach
  status 2 (only 0.3 s), a vanilla voice-slot timing path, not a netplay break.
- **Attempts:**
  1. Log inspection only (no code change): brake and burnout volumes are
     vanilla formulas; the owner accepted the current levels ("i think it is
     ok") and deprioritised the tyre squeal ("not that important").
- **Fix:** none needed (vanilla behaviour; owner accepted).
- status: closed - owner accepted (no fix), 2026-12-18 00:08

### B7: puppet item sounds leak / missing (owner report 2026-12-18 00:2x)
- **Complaint:** (1) host equipped 3 red shells -> the client heard the
  distinctive triple-shell equip chime on the puppet (Luigi) at full volume
  "even though he was out of hearing range". (2) host behind the puppet shot a
  shell -> client heard nothing ("couldn't hear it at all").
- **Log evidence (client logs .1/.2.log, host log 00:20-00:24 run):**
  - client `.2.log` 00:21:24.632/24.865/25.132:
    `sfx-human pos pid=1 PUPPET bits=19008012 (func_800C9060)` and
    `range bank=1 snd=1 ch=4 pid=1 PUPPET dist=0.0 vol=1.000 freq=1.000 pan=64 ...`
    -> the puppet's equip chime plays at dist 0 / vol 1.0 (no range fade).
  - client `.1.log` 00:23:56.865/57.101/57.365: same `pid=1 PUPPET bits=19008012`
    again (second triple equip).
  - host 00:21:24.569/.836/25.069 and 00:23:56.803/57.069/57.303:
    `sfx-human pos pid=0 HOST bits=19008012` -> the host's own chime (fine).
  - no `19008004` (throw) or `29008000` (character voice) line for pid=1
    PUPPET anywhere in the client logs -> the puppet's shell-fire sound is
    never played on the client.
- **Cause (hypothesis, to confirm):**
  - equip: replica triple parent on the client runs vanilla
    `update_actor_triple_shell` (actors.c:2581) -> `func_800C9060(pid=1, 0x19008012)`;
    that voice plays from `&D_800E9F7C[pid].pos` which nothing writes (B1 root
    cause) -> distance 0 -> vol 1.0 always.
  - throw: client replica takes the `Use` event path
    `ReleaseHeldReplica` (NetPuppet.cpp:3627), which likely flips held->free
    in place without the vanilla RELEASED_SHELL animation that emits
    func_800C9060(0x19008004)+func_800C90F4(29008000).
- **Attempts:**
  1. Fix applied:
     - `external.c`: new `AudioPuppetSfx(pid, soundBits)` -> `func_800C1C88(pid,
       gPlayers[pid].pos, gPlayers[pid].velocity, ...)` + `play_sound` (same
       positional/doppler path as `func_800C92CC`). `func_800C9060` and
       `func_800C90F4` now redirect `NetIsPuppetPlayer(pid)` voices to it, so
       puppet item sfx fade with distance/doppler instead of playing from the
       never-written `D_800E9F7C[pid].pos` at dist 0 / vol 1.0. Debug lines
       `sfx-puppet-pos` / `sfx-puppet FAILED`.
     - `NetPuppet.cpp` `ReleaseHeldReplica` shell branch: a puppet shell throw
       now plays the vanilla throw pair (`func_800C9060(pid, 0x19008004)` +
       `func_800C90F4(pid, characterId*0x10 + 0x29008000)`), which the replica
       skipped (it jumps straight to MOVING_SHELL; the vanilla gate is
       PLAYER_HUMAN-only so a puppet never fired it).
     - `build_check.bat` -> `BUILD+SELFCHECK OK`.
- **Fix:** above (2 files: `external.c`, `NetPuppet.cpp`).
- status: fixed, untested (owner re-run: equip chime on puppet fades with
  distance, shell throw audible on the guest).
- ceiling: all puppet shell throws play the sound, including host-side CPU
  filler puppets on the guest (vanilla silences CPU item-use); guest-side audio
  only, no desync risk.

### Log verdict - rig run 2026-12-18 00:08-00:10 (gNetAudioDebug=1, music fix in)

- Host log 3.99 MB / client 9.19 MB; session 00:08:17 host -> Player joined
  00:08:23 -> Race started 00:08:29 -> peer 1 disconnected 00:10:02.
  No `[error]` lines; the only "Failed" strings are the pre-existing SDL
  gamecontrollerdb warnings.
- **B5 verified:** both `spaghettify.cfg.json` still read
  `"gMainMusicVolume": 0.0` after the race (host line 291, client line 470) -
  `update_music_volume` no longer writes the CVar at race start; the synth
  music volume byte follows the slider at 0. Owner: "the music is off now".
- **B4 still good:** both machines start bank-3 engine voices for PUPPET and
  CPU at green light (host 00:08:34.295, client 00:08:34.259, 7 starts each).
  Host puppet doppler `ent=2 pid=1 PUPPET` 663 lines, pitch range
  0.796..1.336 tracking speed; no bank3 FAILED lines.
- **AudioDbg kinds host:** range 11970, doppler 5612, sfx 22, skid 91, rev 25,
  idle 22, bank3 7; client: range 4397, doppler 5340, sfx 13, skid 2, rev 1,
  bank3 7. Client brake count 0 (client did not brake this run).
- **B6 verified as vanilla:** brake vol 0.200..1.000 (avg 0.622), burnout vol
  1.000 - speed-scaled formulas, owner accepted.

---

# Network puppet audio: plan (engine sounds first, small steps)

## Sound debug setting (owner request 2026-12-17) - DONE, build green

**Status: implemented and built (`BUILD+SELFCHECK OK`). Not yet committed** (the
v1 audio commit `d0a607cee` contains only the audio fix; this debug work is a
separate uncommitted diff).

How to turn on: Developer > General > "Netplay Audio Debug" checkbox
(`gNetAudioDebug`), or launch flag `--audiodebug` (same pattern as
`--puppetdebug`), or `gNetAudioDebug: 1` in the instance's config.yml. Lines
appear as `[AudioDbg] ...` in the normal log file.

What was built:
- `src/racing/race_logic.h`: `void NetAudioLog(const char* line);` declaration.
- `src/engine/network/NetPuppet.cpp`: bridge `NetAudioLog` -> `SPDLOG_WARN("[AudioDbg] {}", line)`.
- `src/port/ui/PortMenu.cpp`: checkbox widget in Developer > General.
- `src/port/Game.cpp`: `--audiodebug` sets `gNetAudioDebug=1` and CVarSave().
- `src/audio/external.c` (all gated by `AudioDebugOn()`; cvar re-read once per tick):
  - `AudioKartKind(pid)` classification: pid 0 -> HOST (host machine) / CLIENT
    (guest machine) / HUMAN offline; other karts -> PUPPET (`NetIsPuppetPlayer`)
    or CPU (`PLAYER_CPU` filler).
  - `AudioPidForVoice(sc)` reverse attribution of a bank voice: position
    pointer == `&D_800E9F7C[pid].pos` (human table) or `&D_8018EFD8[i].unk18`
    (doppler entry, pid in `unk30`); otherwise WORLD.
  - `func_800C9A88` (bank-3 positional engine voice start): pid/kind/ch/char/
    unk098/bits, plus "bank3 FAILED ... doppler pool full" on NULL.
  - `func_800C94A4` (human rev voice), `func_800C5E38` (idle voice): pid/kind/bits.
  - `func_800C1E2C` (doppler + pitch): per-entry, throttled 8 ticks (~133 ms):
    dist, raw doppler factor, pitch multiplier, unk098, entry unk34, bits.
  - `func_800C19D0` (range voice update): bank/snd/ch, attributed pid/kind,
    dist, vol scale, freq scale, pan, reverb, status, bits - only logged on an
    actual mixer value change.
  - `func_800C683C` (skid state machine): pid/kind, state old->new, prev bits.
  - `func_800C9060`/`func_800C90F4`/`func_800C92CC` one-shots: pid/kind/bits, and
    "sfx-pos FAILED" when the doppler pool is full.

CVar `gNetAudioDebug` (Developer > General checkbox "Netplay Audio Debug"). When on,
external.c logs through a C-callable bridge `NetAudioLog` (implemented in
NetPuppet.cpp, SPDLOG_WARN "[AudioDbg] ...") what audio reaches the mixer and from
which kart:
- Kart classification for every line: `HUMAN` (this machine's own kart), `CPU`
  (host-side AI filler), `PUPPET` (remote snapshot-driven kart), via
  `NetIsPuppetPlayer`/`PLAYER_CPU` bits.
- Engine voice start (bank-3 positional `func_800C9A88`, human `func_800C94A4`):
  pid, kind, character, camera index, registered/FAILED (doppler pool full).
- Doppler/pitch per positional entry (`func_800C1E2C`): pid, kind, distance to
  camera, raw doppler factor, final pitch multiplier, throttled per entry ~133 ms.
- Range/volume/freq/pan per voice (`func_800C19D0`): bank, sound id, channel,
  distance, volume scale, freq scale, pan, attributed pid via position-pointer
  scan (human table or doppler entry), throttled ~133 ms.
- Skid state changes (`func_800C683C`): pid, kind, old->new state, soundBits.
- One-shot sounds: `func_800C9060`, `func_800C90F4`, `func_800C92CC` with pid,
  kind, soundBits.
All debug output is gated by the CVar with zero cost/behavior change when off.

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
