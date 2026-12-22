# Network puppet and kart audio

## Goal and current scope

Document the current network-kart audio behavior, historical owner reports, deliberate limitations, and unresolved checks. Classic netplay is one local kart plus remote puppet/CPU karts; audio must not change offline/local-human behavior as a side effect.

The current protocol is 35 in [`NetProtocol.h`](../src/engine/network/NetProtocol.h:50). The v24 audio fields are historical additions within that current wire format. [`build_check.bat`](../build_check.bat) is the project build/self-check gate; no build or runtime verification was run for this documentation-only compaction.

## Current implementation

- [`SnapshotKart()`](../src/engine/network/NetPuppet.cpp:803) emits the owner's engine input as `StatePayload.enginePitch` and the owner's `THROTTLE` state as `flags2` bit 1. [`NetPuppet::UpdatePuppets()`](../src/engine/network/NetPuppet.cpp:2560) copies the pitch into the puppet's audio input and reapplies throttle every frame so intervening movement updates cannot clear it.
- [`func_800C8CCC()`](../src/audio/external.c:3009) retains the vanilla human-scoped engine/skid update loop. The removed experiment that ran human rev/idle/skid machinery for every puppet and CPU is not current behavior.
- [`func_800C9A88()`](../src/audio/external.c:3351) starts positional bank-3 engine voices with the kart's real position, velocity, and `unk_098` input. This is the path that provides distance attenuation and doppler for CPU/puppet engines.
- [`update_player()`](../src/code_80005FD0.c:1609) advances the CPU sound-debounce counters for puppets. [`trigger_squish()`](../src/effects.c:691) permits puppets through the audio-only CPU impact-sound path.
- [`AudioPuppetSfx()`](../src/audio/external.c:3106) routes puppet one-shot item sounds through positional/doppler registration instead of the unwritten human-voice position table. [`NetPuppet::ReleaseHeldReplica()`](../src/engine/network/NetPuppet.cpp:3621) emits the vanilla shell throw whoosh and character voice for puppet shell releases.
- Main music volume is applied by [`AudioMusicVolumeByte()`](../src/audio/external.c:415), [`func_800C3F70()`](../src/audio/external.c:1323), and [`func_800CA008()`](../src/audio/external.c:3466). The Main Music Volume slider has a live callback in [`PortMenu.cpp`](../src/port/ui/PortMenu.cpp:193), and [`update_music_volume()`](../src/code_800029B0.c:169) scales the L-button target without overwriting the saved slider value.
- Audio diagnostics are implemented in [`external.c`](../src/audio/external.c:344), bridged by [`NetAudioLog()`](../src/engine/network/NetPuppet.cpp:710), and exposed through the **Developer > General > Netplay Audio Debug** checkbox in [`PortMenu.cpp`](../src/port/ui/PortMenu.cpp:497) or the `--audiodebug` launch flag in [`Game.cpp`](../src/port/Game.cpp:1138). Output is gated by `gNetAudioDebug` and is off by default.

## Historical owner complaints and recorded outcomes

These entries preserve the meaningful complaint/verification history. “Owner-verified” refers only to the dated historical rig run; it is not a current build or two-machine sign-off.

### B1-B3 — engine, brake, and spinout sounds (2026-12-16/17)

- **B1 complaint:** with all CPUs, every engine is audible "like it's my engine": no MK64 doppler pitch shift and no volume drop as CPUs move away. Same for the puppet (P2 Luigi). Vanilla 1P has both.
- **B2 complaint:** doing back-and-forth (braking), no brake sound came from the puppet or anyone.
- **B3 complaint:** pressing brake+accelerate and turning left/right produces no spinout/tyre-squeal sound, neither on another kart nor in first-person view.
- **Recorded cause/fix:** the removed net extension ran human engine/skid machinery for non-human karts. It sourced human voices from an unwritten position table and occupied the limited bank-1 skid voices. The extension was reverted; positional bank-3 engine voices and the mirrored pitch/throttle inputs are the retained solution.
- **Historical status:** owner re-test on 2026-12-17 recorded “own sound seems fixed, i can hear other karts”; later audio logs recorded positional puppet doppler/range and human-only rev/idle/skid lines. Historical build/self-checks passed. This is dated evidence for local-audio restoration and engine voice behavior, not current sign-off for remote puppet brake/spinout parity; current full-field retest remains pending.

### B4 — puppet engine voice and movement audio (historical check, later confirmed)

- The original derived check asked whether per-pid sound state and surface type still needed mirroring. The retained v24 pitch/throttle mirror addressed engine input; surface type and movement-path one-shot sounds remain known limitations below.
- Historical 2026-12-17 logs confirmed bank-3 puppet voices, distance attenuation, and doppler tracking. This is dated rig evidence, not current runtime verification.

### B5 — "couldn't turn off the music" (Main Music Volume 0 still plays; 2026-12-17/18)

- **Complaint:** owner set the music volume to off in the Audio settings, but the race music kept playing. Historical owner follow-up: "music is still there, it comes from the track music".
- **Recorded cause/fix:** race setup and audio reset hardcoded the synth music volume, the slider lacked a live callback, and `update_music_volume()` wrote the slider back to full. The current paths above apply the slider without overwriting it.
- **Historical status:** owner re-test on 2026-12-18 recorded “the music is off now, thank you”; the saved music-volume value remained at zero after the race. Historical build/self-checks passed. Current settings/race-start persistence check remains pending.

### B6 — quiet brake/burnout sounds (2026-12-18)

- **Complaint:** "the burnout wasn't that audible"; owner re-test 00:08: "the tire squeal is not that important, i don't think the original game even had it. the braking sounds are there, but very low, i think it is ok".
- **Recorded outcome:** logs showed vanilla speed-scaled brake volume and full-volume burnout voices. The owner accepted the behavior; no netplay fix was made. This remains a closed historical acceptance, not a current audio-quality verification.

### B7 — puppet item sounds leaked or were missing (2026-12-18)

- **Complaint:** (1) host equipped 3 red shells -> the client heard the distinctive triple-shell equip chime on the puppet (Luigi) at full volume "even though he was out of hearing range". (2) host behind the puppet shot a shell -> client heard nothing ("couldn't hear it at all").
- **Recorded fix:** puppet item voices now use positional/doppler registration, and replica shell release emits the missing throw pair.
- **Historical status:** fixed, untested in the source record; historical build/self-checks passed. The required owner re-run was for distance-faded equip sound and audible guest-side shell throw. No owner confirmation of that retest is recorded here. Current retest remains pending.

## Deliberate limitations and ceilings

- **Movement-path one-shot sounds:** hop, mini-turbo, and boost chirps originate in movement/controller paths that puppets skip. State mirroring does not replicate those events. Upgrade path: explicit audio/event replication where required.
- **Tyre surface:** puppet `surfaceType` is not carried by the current audio mirror. Skid/surface-dependent sound can fall back to the default surface. Upgrade path: replicate the surface byte or the selected surface sound.
- **Human voice scope:** [`func_800C8CCC()`](../src/audio/external.c:3009) intentionally runs the human rev/idle/skid machinery only for the vanilla human scope. Do not restore the reverted all-kart loop; it caused B1-B3. Remote puppet/CPU skid behavior therefore remains a separate verification item rather than a proven consequence of the B1-B3 revert.
- **Voice budgets:** one-player mode has limited bank slots, including two bank-3 engine slots and two bank-1 skid slots in [`D_800EA188`](../src/audio/external.c:116). The scheduler does not guarantee every kart is simultaneously audible at equal loudness. Pool exhaustion is logged when diagnostics are enabled.
- **Puppet item sounds:** [`AudioPuppetSfx()`](../src/audio/external.c:3106) uses the positional path and real kart position/velocity. **Ceiling:** all puppet shell throws play the sound, including host-side CPU-filler puppets on the guest (vanilla silences CPU item-use); this is guest-side audio only, with no desync risk.
- **Brake/burnout level:** vanilla speed-scaled volume remains intentional; B6 was accepted by the owner and is not an open netplay defect.
- **Sibling sliders:** the Main Music Volume fix does not add live callbacks or equivalent reset handling to Sound Effects Volume or Environment Volume in [`PortMenu.cpp`](../src/port/ui/PortMenu.cpp:205). Their behavior was not changed by the music-only request.
- **Diagnostics:** audio debug output is informational and opt-in. It does not establish audible correctness by itself; use a listening two-rig check for sign-off.

## Unresolved verification and next step

No current build, self-check, or runtime result is claimed. After owner review, run [`build_check.bat`](../build_check.bat), then perform a same-build two-rig listening pass covering:

1. Puppet and CPU engine pitch, throttle transitions, distance attenuation, doppler, and one-time voice start.
2. Human rev/idle behavior plus remote puppet/CPU brake, drift, burn-out, spinout, impact, and squish sounds without bank-starvation or duplicate local voices.
3. Puppet equip/throw sounds at near and far distances, including shell throw audibility on the guest.
4. Main music at zero and nonzero values across race start, L-button cycling, restart, and persisted settings; separately record the unchanged sibling-slider limitation.
5. Movement-path chirps and surface-dependent skid audio as known limitations, without treating them as completed replication work.

Historical owner confirmations above remain dated evidence only. All changes remain uncommitted for owner review.
