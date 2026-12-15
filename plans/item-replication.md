# Networked item replication — plan

Build/verify for this and every other netplay change: see **Build + verify**
at the top of `plans/multiplayer-plan.md` (`build_check.bat` does both gates).

## Track item boxes collect for puppets (owner report 2026-12-12)

A "?" track item box (`ACTOR_ITEM_BOX` / hot-air-balloon box) that a PUPPET drove
through did not disappear for other players. Root cause: track item boxes are not
networked (each machine simulates its own), and the collection loop
`evaluate_collision_for_players_and_actors` ([`actors.c`](../src/racing/actors.c))
is skipped for puppets entirely - that exemption exists so DAMAGE resolves on the
owner's machine, but an item box is track geometry, not damage. So a puppet driving
over a box left it on screen forever for everyone.

Fix: puppets now run a box-only collection pass - they collect `ACTOR_ITEM_BOX` /
`ACTOR_HOT_AIR_BALLOON_ITEM_BOX` locally (state 3 = deflate + respawn, same as
vanilla) while staying exempt from every damage item. The item roll stays on the
owner's machine; only the box disappearing is mirrored locally.

## LAN bugfix round 2 (2026-11-26, protocol v8)
Reports: (a) a banana nobody drives over never disappears, on every machine;
(b) a thrown fake item box is invisible to the other players.
- Root cause (a): free items (ground banana, rolling shell) that died to a
  LOCAL collision on machine X were never announced. `ReportItemHit` only
  forwarded *held* replicas, so the owner's real copy (and third peers'
  ghosts) survived forever. Fix: new `ItemEvent::Consume` (v8) broadcast from
  `destroy_destructable_actor`'s report hook whenever the dead state is a
  hittable free state (`FreeHitState`, incl. landed `BANANA_ON_GROUND`); every
  machine's consumer kills its own copy via `FindFreeItemActorNear` (owner +
  type + impact position match — free items carry no instance id, but every
  machine simulated the same actor from the same Use event). Reentrancy guard
  `sApplyingRemoteEvents` stops the consumer's own destroys from re-broadcast.
  The prune path's manual fake-box deflate needed its own emit (it skips
  destroy_destructable_actor). Shells had the same latent bug (masked by their
  expiry timer) and ride the same fix.
- Root cause (b): `Actor::velocity[0..2]` (0x24) aliases
  `FakeItemBox::playerId/targetY/unk_02C`. The replica-release helper wrote
  position+velocity over those bytes, so the box lost its owner: the collision
  self-drop filter then matched wrong karts, the update loop indexed
  `gPlayers[]` with a speed value, and vanilla's drop `someTimer = 100` was
  missing (hit window ended instantly). Fix: `ReleaseHeldReplica`'s fake-box
  branch re-sets `playerId`, `targetY` and `someTimer` after the shared
  pos/vel copy.
- Also fixed in the same round: puppet prune only matched `DROPPED_BANANA`,
  never landed `BANANA_ON_GROUND`, so a puppet could drive over ground bananas
  forever without consuming them.
- Follow-up (same day): peer fake boxes clipped halfway into the ground —
  both replica drop paths hand-copied `targetY = pos[1]` (the held height)
  while vanilla's release `func_802A1064` seats `targetY = terrain probe +
  8.66`. Both paths now call the vanilla helper; its `unk30` probe is fresh
  in each (held replica re-probes per frame; actor_init probes at spawn).
- Selfcheck pins: `kProtocolVersion >= 8`, `Consume == 7`, Consume round-trip
  carries x/y/z.

## Boo netplay (2026-11-26)

Vanilla has TWO Boo halves; both must cross the wire:
A. Grant/steal: a box roll of ITEM_BOO spins the window, then `func_8007B040`
   (update_objects.c) picks a random *other local* player with a filled item
   window, copies the item into the thief's window and clears the victim's.
   If nobody holds an item → empty grant (file-not-found sound).
B. Use: `trigger_boo` sets BOO_EFFECT + BECOME_INVISIBLE; `apply_boo_effect`
   fades `player->alpha` (self) and `gPlayerOtherScreensAlpha` to
   ALPHA_BOO_EFFECT, self-ending after BOO_EFFECT_DURATION with a fade back.
   While set, every item-collision case breaks early: Boo passes through
   bananas/shells/fake boxes (items SURVIVE — unlike Star, which consumes).

Netplay design (as shipped):
1. Mirror each slot's window item via a new `StatePayload.windowItem` byte
   (raw game ITEM_* value, read from `player->currentItemCopy`): the window,
   not the actors, is the inventory between pickup and use (a held actor is
   only spawned on button press), so this one byte per snapshot covers box
   rolls, hot-air-balloon grants and the host's CPU filler for free. Fed on
   every snapshot into `mSlotKnownItem[]`.
2. Steal: `func_8007B040` calls `NetBooStealTarget` before its local scan for
   the local human kart (pid 0): pick a random victim from the mirror — lobby
   humans first, filler rows as fallback — broadcast `BooSteal`
   (slot=thief, targetSlot=victim, itemId=stolen) and supply the value to the
   vanilla window machinery (which clears the held copy, shows the icon and
   runs the steal animation exactly like a local steal). On a miss vanilla's
   local scan proceeds unchanged (the CPU fallback for a host stealing its own
   filler; guests see the filler's real contents via the mirror, so their
   Boo works too). No candidate at all → empty grant, vanilla's
   nobody-has-an-item case. `BooSteal` consumer: victim machine resets its
   real window like vanilla's steal path (destroy_destructable_actor on a
   still-held item as a race safety); peer machines drop any replica.
3. Invisibility/invulnerability: BOO_EFFECT mirrored via `StatePayload.flags2`
   bit0 (protocol v7). Rising edge seeds `gPlayerBooEffectStartTime[pid] =
   gCourseTimer` and clears particlePool0 (mimics trigger_boo's human block);
   NetPuppet calls `apply_boo_effect` every frame for boo-puppets so the fade
   in/out runs on every machine (the expiry fade-back is timer-driven in the
   vanilla function, so it happens even with a late bit-clear). Intangibility:
   `PruneItemsInsidePuppets` skips ALL hits while the puppet carries
   BOO_EFFECT — item survives on every screen, matching vanilla on the owner's.
   (BECOME_INVISIBLE is deliberately NOT mirrored: every reader gates it on
   PLAYER_HUMAN, which puppets lack.)

Subtasks (implementation order):
- [x] Protocol: `NetItem::Boo=11` (0x0B = ITEM_BOO; star 0x0A never crosses the
      wire), `ItemEvent::BooSteal=6`, `StatePayload.flags2` + `windowItem`, v7 + selfcheck.
- [x] Window mirror fed from the snapshot `windowItem` byte on every kart (own
      karts included) + local claim/steal bookkeeping on BooSteal.
- [x] `func_8007B040` hook (`NetBooStealTarget` extern-C, race_logic.h) before
      the local scan, humans-first pick, vanilla local scan kept as fallback.
- [x] `BooSteal` consumer: victim resets its real window (+held-actor safety);
      peers drop replicas; mirrors updated on all machines.
- [x] Snapshot flags2 emit + puppet mirror (BOO_EFFECT, timer seed, particle
      clear, per-frame `apply_boo_effect`).
- [x] Prune: BOO_EFFECT = full pass-through (no destroy); Star keeps consume-without-tumble.
- [x] Build + selfcheck green. LAN verification: manual (two instances,
      protocol v7 both sides).

## Context (already built, do not redo)
- `NetProtocol.h`: `EventPayload { type, slot, itemId, targetSlot, x,y,z, vx,vy,vz, extra }` (v2, serialized).
- `NetSession`: `BroadcastItemEvent(ev)` sends (client→host→relay all); host validates `ev.slot` claim but **overwrites** it with `mLocalSlot` — must change so the host can attribute filler karts (see step 5). `ConsumeItemEvent(out)` drains a deque; host also receives its own relays.
- `NetPuppet`: runs `Tick()` every frame while racing; knows slot↔playerId map (`PlayerIdForSlot`), puppet set (`mPlayerOfSlot`, `sPuppetMask`), and `NetLocalDrivesPlayer`-style ownership.
- Hooks declared in `race_logic.h` but unimplemented/uncalled: `NetLocalDrivesPlayer`, `NetBroadcastItemUse`, `NetBroadcastThunder`. `NetIsPuppetPlayer` exists but has no call site yet.
- `race_logic.c:788` and `menu_items.c` pause guards already reference `NetIsGuestClient` etc. — those compile and link fine today.

## Design: held→free actor watcher (one emit point, not six)
Every throw/drop path converges on the same engine state within one frame:
`state: HELD_* → (RELEASED_*) MOVING_SHELL / DROPPED_BANANA / FAKE_ITEM_BOX_ON_GROUND`, with `playerId`, `pos`, `velocity` set before the frame's actor-update pass. The watcher scans the actor list once per frame after the engine updated it and emits an event on any transition it observes for a player this machine drives. No changes to any `update.inc.c`.

## Subtasks

1. **NetPuppet.cpp — ownership + emit**
   - Implement `extern "C" int NetLocalDrivesPlayer(s32 pid)`: Offline → 1; racing as Host → 1 for every pid except puppet pids; Client → only pid 0 (its own kart).
   - `SlotForPlayerId(pid)` inverse helper (mirror of `PlayerIdForSlot`, needs `net.LocalSlot()`).
   - `NetPuppet::SyncItems(net)`: prev-state table `int16_t mPrevItemState[kNumActorSlots]` sized to the max actor list (100; see `gActorList`/`CM_GetActorSize()` — clamp to `CM_GetActorSize()` each frame, actors can grow). Iterate `CM_GetActor(i)`, skip `flags == 0`. For types {BANANA, GREEN_SHELL, RED_SHELL, BLUE_SPINY_SHELL, FAKE_ITEM_BOX}: read `playerId` (per-type offsets: shell `playerId` field, banana `playerId` field, fake box `playerId` f32 field), skip unless `NetLocalDrivesPlayer(pid)` and previous state was HELD_* while current is a free state. Emit `EventPayload{ Use, slot=SlotForPlayerId(pid), itemId=NetItemForActor(type), targetSlot=kNoSlot, pos/vel fix16 }` via `net.BroadcastItemEvent`. Update the table for every actor index each frame.
   - NetItem ↔ actor type: Banana=1↔ACTOR_BANANA, GreenShell=3↔ACTOR_GREEN_SHELL, RedShell=5↔ACTOR_RED_SHELL, BlueSpinyShell=7↔ACTOR_BLUE_SPINY_SHELL, FakeItemBox=9↔ACTOR_FAKE_ITEM_BOX (values already chosen to equal the game's ITEMS enum, so the "mapping" is a direct cast for these; only the state check filters what gets emitted).
   - `NetBroadcastThunder(pid)`: emit `EventPayload{ type=Thunder, slot, itemId=Thunderbolt }` (extra=0). `NetBroadcastItemUse(...)`: helper for explicit callers (kept for the already-declared hook; watcher covers the game paths).
   - Triple shells need no special case: each child carries `playerId` and the held→free transition — the watcher catches children automatically.

2. **NetPuppet.cpp — consume + spawn**
   - `ApplyRemoteItems(net)` each frame: `while (net.ConsumeItemEvent(ev))`:
     - `pid = PlayerIdForSlot(ev.slot, net.LocalSlot())`; ignore `ev.slot == net.LocalSlot()` (echo of our own throw — engine already spawned it locally).
     - Spawn `add_actor_to_empty_slot(Vec3f pos, Vec3s rot{0}, Vec3f vel, actorType)` with `FromFix16` values; then per type set `playerId = pid` and the free state:
       - banana: `state = DROPPED_BANANA`, `unk_04` = `ev.extra` (settle timer) if non-zero.
       - green/red/blue shell: `state = MOVING_SHELL`, `someTimer = 30`, `pathIndex` left 0; then `add_green/red/blue_shell_in_unexpired_actor_list(index)` (declared in `code_80005FD0.h`) so the shell despawns like a local one.
       - fake box: `state = FAKE_ITEM_BOX_ON_GROUND`, `targetY = pos[1]`, `sizeScaling = 1.0`.
     - thunder (`itemId == 8`): loop players, skip source pid, `gPlayers[i].effects |= LIGHTNING_STRIKE_TRIGGER` and set `gPlayers[i].unk_258`-style timer — copy exactly what `use_thunder_item` (actors_extended.c:903) does to other players, minus the sound/item bookkeeping.
   - Solo test (`IsSoloTest`): skip both watcher emit and consume (no peers).

3. **Damage guard (one line, shared)** — `actors.c:2186` `evaluate_collision_for_players_and_actors`: add `&& !NetIsPuppetPlayer(i)` to the player-loop condition. Puppets are hit on their owner's machine instead; the effect flows back via their kart snapshot. This is the single shared damage loop, so no other call sites need the guard.

4. **Thunder emit hook** — `use_thunder_item` (actors_extended.c): call `NetBroadcastThunder(player - gPlayers)` before returning (no-op offline via session state).

5. **NetSession.cpp** — `BroadcastItemEvent`: stop overwriting `relay.slot` when `mRole == Role::Host` (host legitimately acts as AI fillers whose slot differs from its own); keep the overwrite for clients (never trust a client's claim).

6. **tests/net_selfcheck.cpp** — extend `TestRoundTrips` EventPayload case: fill all v2 fields (`vx,vy,vz,extra`) and assert they round-trip; add an explicit check that `kProtocolVersion == 2`.

7. **Build + verify** — `cmake --build build` (existing net sources already in CMakeLists), compile `tests/net_selfcheck.cpp` standalone and run it. Two-instance LAN smoke test stays manual (same as previous net milestones).

## Deliberate cuts (ponytail)
- No position/velocity re-simulation of projectiles between peers — each machine owns its own copies; hits resolve locally and damage travels through the existing snapshot channel. Ceiling: rare visual disagreement on a shell that dies at different frames.
- Kiwano fruit (power-proximity item, per-player actor already) and POW/super- mushroom/star items are not in the protocol at all — leave for later milestones.
- Thunder payload is fire-and-forget (no strike ordering): acceptable since it's an instantaneous effect.

## Item coverage status (as of 2026-11-26)

Fully networked (held replica + throw + hit effects cross the wire):
- Banana, Banana bunch (per-banana `bananaId` slots), Green shell, Triple green, Red shell,
  Triple red, Blue spiny shell, Thunderbolt (flash + shrink + slowdown mirrored on puppets),
  Fake item box.
- Mushroom boost: self-effect; the owner's boosted speed/positions flow through the 20 Hz
  state stream, so it *appears* to work — but no wire id: no exhaust-flame visual and no
  held-mushroom icon on other machines. Boost is instant so nothing desyncs.

Implemented via state mirror (no wire id, snapshot-driven like tumbles/thunder):
- Star (2026-11-26): `STAR_EFFECT` = `StatePayload.flags` bit7. Owner's bit is authoritative;
  the puppet mirror sets/clears it each snapshot (rising edge seeds
  `gPlayerStarEffectStartTime[pid] = gCourseTimer` so the shimmer + star particles run the
  right duration on every screen). `PruneShellsInsidePuppets` pops shells without applying
  the tumble when the puppet carries the bit — the snapshot-channel equivalent of vanilla's
  per-frame `HIT_TRIGGERS` wipe in `update_player_controller`, which puppets skip. Thunder
  immunity needs nothing extra: only the owner's own machine strikes its own kart, where the
  vanilla star filter already applies. Star *music* ducking stays owner-local (audio, no
  wire). Ceiling: the 20 Hz mirror window means a shell landing in the ~50 ms before the
  bit arrives can still tumble a freshly-started star.

Not a problem (verified 2026-11-26, was previously listed here as work): item boxes are
correct by design. Each machine spawns identical boxes from course data and owns its own
field; the puppet exemption (`!NetIsPuppetPlayer`, actors.c:2196) guarantees every kart's
box roll happens exactly once, on its owner's machine, and the rolled item reaches everyone
as the held-actor Equip replica. Respawn is a local timer on an always-present box, so it
runs normally on every screen. `mRaceSeed` is unused by this design — leave it (harmless)
or delete it. Only residue is cosmetic: a box a puppet ate is still standing on your screen.

Remaining work:
1. Mushroom/double/triple/super: give held mushrooms wire coverage (Equip/Hold events + the
   held-icon HUD + boost flames), if visual parity is wanted beyond the synced speed.
2. Bananas / fake boxes vs puppets (2026-11-26): `PruneShellsInsidePuppets` became
   `PruneItemsInsidePuppets` — dropped bananas and grounded fake boxes are now consumed on
   every screen when a puppet drives over them (fake boxes also get the vertical tumble;
   bananas are consumed only, since the 0x800 banana-spin animation is driven by the
   controller path puppets skip and nothing would clear the bit — the owner's kart does
   spin for real on its own machine and that shows through the position/speed streams).
   This fixes the observed "bananas removed per-player" desync and the stale-copy
   double-hit that could spin your own trailing kart.
3. Boo: no support at all. Needs an item-steal transfer event + invisibility mirror
   (`BOO_EFFECT` bit + `PLAYER_INVISIBLE_OR_BOMB`) — biggest remaining feature.
4. Battle balloons: pops run in owner-side effect code; balloon-count mirroring for puppets
   is unverified (needs LAN test; may already sync via existing paths).
5. Kiwano / POW: not in the base-NA game set used here — park.
