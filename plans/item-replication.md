# Networked item replication

## Goal and scope

Keep the current classic host/client item model documented without reopening completed implementation work. This plan records source behavior and known ceilings; it is not a runtime sign-off.

The current wire protocol is 35 in [`NetProtocol.h`](../src/engine/network/NetProtocol.h:50). Build and self-check instructions remain centralized in [`multiplayer-plan.md`](multiplayer-plan.md); [`build_check.bat`](../build_check.bat) is the project gate. No build or runtime verification was run for this documentation-only compaction.

## Current behavior and file locations

- [`NetItemForActor()`](../src/engine/network/NetPuppet.cpp:1048) assigns wire ids to bananas, banana bunches, single/triple shells, blue spiny shells, and fake item boxes. [`NetPuppet::SyncItems()`](../src/engine/network/NetPuppet.cpp:3363) watches locally owned actor transitions and emits `Equip`, `Use`, and related item events after the engine update. Parent/child ids preserve triple-shell and banana-bunch releases.
- [`NetPuppet::SpawnHeldReplica()`](../src/engine/network/NetPuppet.cpp:3527) and [`NetPuppet::ReleaseHeldReplica()`](../src/engine/network/NetPuppet.cpp:3621) create or update peer replicas. [`NetPuppet::ApplyRemoteItems()`](../src/engine/network/NetPuppet.cpp:3911) consumes events and also handles Thunderbolt, `Hit`, `Stow`, `Consume`, and `BooSteal`.
- [`NetSession::BroadcastItemEvent()`](../src/engine/network/NetSession.cpp:916) relays item events while retaining owner-slot semantics for events reported about another kart. [`NetSession::HandleEventPacket()`](../src/engine/network/NetSession.cpp:1889) validates/relays events, including the special owner-slot cases for free-item consumption and Battle hits.
- [`NetPuppet::ReportItemHit()`](../src/engine/network/NetPuppet.cpp:3489) reports held-item hits to the owner. The file-local [`BroadcastFreeConsume()`](../src/engine/network/NetPuppet.cpp:3336) reports destruction of a free item; [`NetPuppet::ConsumeFreeItem()`](../src/engine/network/NetPuppet.cpp:3734) removes the matching local copy by owner, type, and approximate impact position.
- [`evaluate_collision_for_players_and_actors()`](../src/racing/actors.c:2196) keeps general player/actor collision resolution on locally driven karts. Its puppet-only branch collects normal and hot-air-balloon track item boxes locally, while the item roll remains on the owner's machine.
- The file-local [`PruneItemsInsidePuppets()`](../src/engine/network/NetPuppet.cpp:3238) handles free shells, dropped/landed bananas, and grounded fake boxes overlapping puppets. It also reports Battle hits and applies the local non-Battle tumble behavior.
- [`SnapshotKart()`](../src/engine/network/NetPuppet.cpp:803) carries item-window, Star, Boo, Thunderbolt, and Battle state in [`StatePayload`](../src/engine/network/NetProtocol.h:521). [`NetPuppet::UpdatePuppets()`](../src/engine/network/NetPuppet.cpp:2560) mirrors the item-window mirror, effect bits, and Battle balloon/ghost state.
- [`NetPuppet::BooStealGrant()`](../src/engine/network/NetPuppet.cpp:3756) selects a remote item-window victim from the snapshot mirror, preferring occupied lobby slots and using AI fillers as fallback. [`NetPuppet::ClearLocalItem()`](../src/engine/network/NetPuppet.cpp:3809) clears the victim's real window and any still-held actor; [`NetPuppet::ClearReplicaActors()`](../src/engine/network/NetPuppet.cpp:3890) removes peer replicas.

Snapshot cadence is configured by [`kStateIntervalMs`](../src/engine/network/NetSession.cpp:52), currently 16 ms. It is a target interval, not a guarantee: [`NetSession::Tick()`](../src/engine/network/NetSession.cpp:818) runs from the rendered-frame path, so actual cadence depends on frame pacing.

## Coverage and deliberate limitations

### Actor and event replication

- Banana, banana bunch (including per-banana child identity), green shell, triple green shell, red shell, triple red shell, blue spiny shell, and fake item box.
- Held replicas, release/throw, hit/stow cleanup, and free-item consumption are implemented through the event paths above.
- Fake-box release restores the aliased owner field and uses the vanilla terrain-seating helper; this preserves the owner/timer/drop-height behavior without adding a second physics simulation.
- Thunderbolt is event-only, with no actor: [`NetBroadcastThunder()`](../src/engine/network/NetPuppet.cpp:302) sends the use event, receivers apply local strikes, and owner snapshots carry the resulting effects.

### Snapshot/window/effect replicated, with different presentation limits

- **Item window:** every snapshot carries the raw window item, used for Boo targeting, CPU-filler visibility, and mid-race handoff. This does not make every item an actor replica.
- **Star:** owner-authoritative `STAR_EFFECT` is mirrored through snapshot flags. Puppet item pruning consumes items without applying the tumble while Star is active. Star music ducking remains owner-local. The snapshot window means a hit arriving just before the effect bit can still produce a local tumble.
- **Boo:** window stealing and `BOO_EFFECT` are implemented. The effect bit drives the fade and item pass-through. The separate `BECOME_INVISIBLE` bit is emitted from kart props, but its puppet application is inside the Battle-only branch; do not count that bit as general ordinary-puppet invisibility replication.
- **Mushroom family:** the window byte can carry a mushroom id for Boo/window purposes, but mushrooms do not have actor `Equip`/`Use` replication in [`NetItemForActor()`](../src/engine/network/NetPuppet.cpp:1048). Owner motion can appear on peers through kart snapshots. There is no dedicated mushroom actor/event path or mirrored `BOOST_EFFECT` field, so held-mushroom icon and boost-flame parity are not established by this path.
- **Kiwano/POW:** Kiwano actors exist in the engine, but they are not mapped by [`NetItemForActor()`](../src/engine/network/NetPuppet.cpp:1048); POW is not part of this replication coverage. Neither is being added by this documentation task.
- **Battle balloons:** current source carries balloon count, packed per-balloon status, alpha, and ghost state through [`StatePayload`](../src/engine/network/NetProtocol.h:600). Current two-rig Battle item/pop verification remains pending; do not infer runtime correctness from the fields alone.

### Track item boxes

Track item boxes are locally simulated course geometry, not replicated actor instances. The current puppet branch in [`evaluate_collision_for_players_and_actors()`](../src/racing/actors.c:2220) deflates the local box so it respawns like vanilla while preserving the general damage exemption. The item roll is owner-authoritative; the box's visual disappearance/respawn is local. Detonated-ghost puppets are excluded from that collection branch.

## Completed historical work and owner evidence

These are historical implementation records, not new verification claims.

- **2026-11-26 free-item reports:** the recorded reports were that a banana nobody drove over never disappeared on every machine and that a thrown fake item box was invisible to other players. `Consume` and fake-box release repairs are implemented in the current paths above. Historical self-check assertions were added; a current build/self-check rerun and same-build two-rig confirmation remain pending.
- **2026-11-26 Boo work:** window mirroring, `BooSteal`, Boo effect mirroring, and item pass-through were implemented and historical build/self-checks passed. The old LAN note said manual verification was required; it is not evidence of a current passing run. Current Boo steal/fade/pass-through retest remains pending.
- **2026-12-12 track-box report:** the recorded report was that a puppet driving through a “?” track item box left it on other players' screens; the source comment also records the owner wording “the question box does not disappear for other players.” The puppet-only local collection branch is present. Current visual verification remains pending; retest normal and hot-air-balloon boxes on both machines, including respawn and the detonated-ghost exclusion.
- **Historical build record:** [`tests/net_selfcheck.cpp`](../tests/net_selfcheck.cpp:64) contains round-trip assertions for state fields, item events, Boo stealing, free-item consumption, and protocol floors. These assertions are source evidence only until [`build_check.bat`](../build_check.bat) is run again.

## Deliberate ceilings

- Each machine simulates its own free-item copies; projectiles are not deterministically re-simulated from a shared physics timeline. Hits and consumption are reported through events and kart snapshots. **Ceiling:** simultaneous destruction or different expiry frames can leave brief visual divergence. Upgrade path: explicit instance identity and ordered hit/consume events.
- Free-item `Consume` matching uses owner + type + impact position because free items have no instance id. **Ceiling:** nearby same-type items can be ambiguous after divergence. Upgrade path: add a replicated instance id.
- The file-local [`PruneItemsInsidePuppets()`](../src/engine/network/NetPuppet.cpp:3238) has no per-kart hit cooldown. **Ceiling:** multiple contacts in one snapshot window can restart a tumble. Upgrade path: mirror a hit id, as the Battle hit path does.
- Banana hits on puppets consume the item but do not directly apply the puppet-only controller spin animation. The owner's real reaction reaches peers through snapshots. **Ceiling:** the remote banana-spin presentation can differ from the owner's controller animation.
- Snapshot-driven Star/Boo/Thunder/Battle presentation follows the snapshot cadence and owner simulation. It is not a substitute for owner-side authoritative collision resolution.
- This compaction does not request new item types, projectile physics re-simulation, or a protocol redesign.

## Unresolved verification and next step

No current build or runtime result is claimed. After owner review, run [`build_check.bat`](../build_check.bat), then perform a same-build two-rig pass covering:

1. Bananas, landed bananas, bunch children, single/triple shells, blue shells, fake boxes, free-item consumption, and simultaneous hits.
2. Track-box collection/respawn for a puppet, including hot-air-balloon boxes and detonated-ghost exclusion.
3. Boo steal from human and AI-filler windows, empty-grant behavior, fade, invisibility presentation, and item pass-through.
4. Star immunity/consumption, Thunderbolt strikes, and mushroom window versus boost/visual limitations.
5. Battle balloon counts, departing statuses, pops, hit deduplication, and ghost transitions.

Until those checks pass, keep implementation status separate from runtime verification. All changes remain uncommitted for owner review.
