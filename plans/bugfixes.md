# Consolidated bugfix plans

Canonical bug log consolidated on 2026-12-21.

Each source section preserves the original complaints, investigations, attempts, fixes, and status notes. The former per-area files are retired after this merge; no commits were created.

---


## Source: plans/bugfix-net-battle.md (merged)

# Bugfix: net Battle hit feed / balloon board / ghost bomb (owner report 2026-12-19)

Canonical bug list for this round. Earlier analysis of the same complaints lives in
`plans/net-battle-plan.md` > `## Bugs (owner report 2026-12-19)`; reference it, do not
re-copy code dumps here. Work **one bug at a time, in order**. No pre-searching later
bugs. Max 3 attempts per bug, then stop and ask the owner.

## Bugs (verbatim, owner order)

1. "put the feed in top right and scale it better to the screen size."
2. "bring back the balloon count, you are now only showing the hit count. the hit count should only be shown if the option is activated. also remove total hit counts and the total players alive count."
3. "the ghost bomb does not detonate another player, it simply disappears and the other player takes no damage."

---

## Bug 1: hit feed placement + scaling

- Status: fixed, untested
- Expected: hit feed banners sit top-right and scale with the screen/window like the rest of the HUD.
- Actual: banners sit top-centre at widget font size (unscaled), no window scaling.
- Minimal code area (from earlier research): `src/port/ui/NetOverlay.cpp` banner draw sites only.
- Cause: both banner draw sites centred at `WorkSize.x * 0.5` and used `ImGui::CalcTextSize` (widget-size, unscaled font); the Battle branch had no background pill at all.
- Attempts:
  1. Added one shared `DrawFeedBanners()` (font API at `fs = GetFontSize() * WindowScale()`, `TextW`/`LineH` scaled metrics, right-aligned `x = WorkPos.x + WorkSize.x - 16*scale - w`, stack grows downward, faded pill) and replaced both Battle-branch and rank-list-branch inline draws with it.
- Fix: `src/port/ui/NetOverlay.cpp` only; `build_check.bat` green (`BUILD+SELFCHECK OK`).

## Bug 2: balloon count back, hit count only when option on, drop totals

- Status: fixed, untested
- Expected: left Battle board keeps the balloon count column; hit column only appears when `gMultiplayer.BattleHitFeed` is on; no "players alive" total, no "total hits" total.
- Actual: board header reads "BATTLE N alive M hits", hit column always drawn; result board has MATCH HITS total; balloon column looks replaced by hits.
- Minimal code area: `src/port/ui/NetOverlay.cpp` (`DrawBattleLiveBox`, `DrawBattleBoard`).
- Cause: the v26 H6 rework replaced the board header with `"BATTLE %d alive %d hits"` (using `net.BattleHitTotal()`), drew the "Hits" caption + column unconditionally, and added a `MATCH HITS` total line to the result board; the balloon badge column lost its "Balloons" caption and `alive` was still counted.
- Attempts:
  1. Removed `alive` + both totals (header back to bare `BATTLE`), added an always-on "Balloons" caption over the badge column (badge column widened to `badgeColW = max(badge, TextW("Balloons"))`), made the "Hits" caption + column conditional on `CVarGetInteger("gMultiplayer.BattleHitFeed", 0)` in `DrawBattleLiveBox`, made result-board per-kart hit counts conditional on the same CVar and deleted the `MATCH HITS` line (header `lines[]` back to `4 + kMaxPlayers`).
- Fix: `src/port/ui/NetOverlay.cpp` only; `build_check.bat` green (`BUILD+SELFCHECK OK`).

## Bug 3: ghost bomb vanishes without damaging the live kart

- Status: fixed, untested
- Expected: a ghost bomb touching a live kart detonates on it: the live kart tumbles and loses a balloon; the bomb resets/disappears as before.
- Actual: bomb simply disappears on reset; the live kart keeps its balloons and takes no damage.
- Minimal code area (from earlier research): `src/racing/race_logic.c` ghost branches in `func_802903D8`, the netplay relay in `src/engine/network/NetPuppet.cpp` (ghost reset/touch handling), plus `src/engine/network/NetProtocol.h` if a wire event is needed.
- Notes from earlier logs: classic 2-rig run at 16:49:27 pair 0+1 on the CLIENT saw bomb+live local=1/0 -> reset the bomb, victim a puppet so no tumble raised; the HOST (victim owner) never saw the overlap (interpolated bomb pose), so no tumble raised anywhere. Both machines never raise the victim trigger -> no balloon pop.
- Cause: ghost-bomb contact is judged in `func_802903D8` independently per machine; the bomb's owner sees the live puppet overlap (local=1/0) and only resets its bomb + raises VERTICAL_TUMBLE_TRIGGER if the victim is local (it is not), while the victim's owner sees the buffered bomb puppet at a slightly different pose and misses the overlap entirely. Result: bomb resets (BattleGhost relay vanishes it on both screens) and nobody raises the vanilla tumble/balloon chain (`VERTICAL_TUMBLE_TRIGGER` -> `trigger_vertical_tumble` -> effects HIT_BY_STAR_TRIGGER -> `func_8008F494` sets UNKNOWN_BATTLE_VAR -> `func_8008F5A4`/`pop_player_balloon`, which the fake-item-box collision proves works in Battle).
- Attempts:
  1. Relaxed `NetReportBattleHit` emitter gate for `kBattleHitGhostBomb` only: any detector (usually the bomb owner) may emit, deduped by a new shared `sGhostHitFiredTick[8][8]` window (`GhostHitOpen`/`GhostHitMark` reusing `KartBumpWindowOpen`, reset in `OnRaceStart`; separate table so KartBump cannot swallow it); in `ApplyRemoteItems` on `kBattleHitGhostBomb` receipt the victim's owner dedupes with the same window and raises `VERTICAL_TUMBLE_TRIGGER` on its local victim kart (rising edge), then counts/banners via `ApplyBattleHit`.
  2. `race_logic.c` bomb-vs-live branches: added the `else if (oneLocal)` emit for the bomb's owner when the victim is a puppet (both operand orders), with `[NetBattle] ghost hit recv -> tumble` diagnostics.
- Fix: `src/engine/network/NetPuppet.cpp` (`GhostHitOpen`/`GhostHitMark`, emitter gate, apply-receipt tumble), `src/racing/race_logic.c` (two `else if (oneLocal)` emits), `build_check.bat` green (`BUILD+SELFCHECK OK`).

---

## Execution order
1. Bug 1 only: fix banner placement/scaling -> `build_check.bat` -> update this MD.
2. Bug 2 only: fix balloon/hits board display -> `build_check.bat` -> update this MD.
3. Bug 3 only: fix ghost bomb damage relay -> `build_check.bat` -> update this MD.
4. Final: changed-file list, no commit, suggest message.

---

## Bugs (verbatim, owner order 2026-12-19, round 2)

1. "green shells sometimes hit the target but remain there"
2. "green shells sometimes hit the target but it does not damage the player"
3. "after starting a new match, one player had 3 green shells from the start orbiting around him"

---

## Bug 4: green shell hits target but remains there

- Status: fixed, untested
- Expected: a green shell that lands a hit is destroyed/consumed on the hit (so it cannot hover or re-hit).
- Actual: sometimes the shell hits its target but stays on the field.
- Minimal code area: shell collision + replicated shell hit/consume paths (`NetSession.cpp` relay + `NetPuppet.cpp` Consume apply).
- Cause: the victim's machine detects a hit on a REPLICATED free shell and reports `ItemEvent::Consume` (`BroadcastFreeConsume`), whose `slot` is the shell's OWNER slot. For a guest sender, `NetSession::BroadcastItemEvent` rewrote `relay.slot = mLocalSlot` (only Hit/Stow/BattleHit were exempt), so the host relayed the Consume naming the VICTIM as owner; `ConsumeFreeItem` then looked for a shell owned by the wrong pid (`FindFreeItemActorNear`) and never destroyed the real shell -> it kept rolling on the owner's screen ("remains there"). Second gap: the host's `HandleEventPacket` used-bit gate dropped Consume reports whose owner is an unclaimed CPU filler slot.
- Attempts:
  1. Exempted `ItemEvent::Consume` from the guest slot rewrite in `BroadcastItemEvent` (owner slot must survive the relay).
  2. Added a Consume branch in `HandleEventPacket` host validation: range-check `slot`/`targetSlot` only (filler owners pass), relay + queue unchanged.
- Fix: `src/engine/network/NetSession.cpp` only; `build_check.bat` green (`BUILD+SELFCHECK OK`).

## Bug 5: green shell hits target but does not damage it

- Status: fixed, untested
- Expected: a green shell hit tumbles the victim and pops a balloon in Battle.
- Actual: sometimes the hit registers visually/sound but the target keeps driving (no tumble, no balloon pop).
- Minimal code area: `NetPuppet.cpp` prune/BattleHit paths + `NetPuppet.cpp` receipt handler (BattleHit), `actors.c` collision emit (unchanged from prior round).
- Cause: the attacker's machine saw the overlap on its PUPPET replica first (`PruneItemsInsidePuppets`) and destroyed the replicated shell, while the victim's owner machine never resolved the hit locally (its replica got consumed before its own collision tick). The prune only called local effect functions on the puppet (host log: `balloon mirror pid=1 1->2` flapping, owner snapshot kept re-syncing 2). The victim's real kart got no trigger -> no tumble, no balloon pop. `NetReportBattleHit` also still gated emitters to `NetLocalDrivesPlayer(victimPid)`, so the attacker-side detection could not relay the hit.
- Attempts:
  1. Unified the duplicate window into `sHitFiredTick[16][8][8]` keyed per cause (`HitPairOpen`/`HitPairMark`, reset in `OnRaceStart`); dropped the victim-local emitter gate in `NetReportBattleHit` so either detector (victim owner's collision or attacker's prune / ghost-bomb overlap) may emit.
  2. `PruneItemsInsidePuppets` in Battle no longer applies the local effect to the puppet; it emits `NetReportBattleHit(OwnerPid, victimPid, NetItemForActor)` (Star/Boo immune skipped) so the victim's owner raises the trigger. In `ApplyRemoteItems` on BattleHit receipt, the victim's owner dedupes via `HitPairOpen` and raises the vanilla trigger `BattleHitTrigger(cause)` (green -> LOW_TUMBLE, red/blue -> HIGH_TUMBLE, banana -> HIT_BANANA, fake box/ghost bomb -> VERTICAL_TUMBLE, star -> HIT_BY_STAR) on its local kart (Star/Boo immunity preserved) with a `battle hit recv -> trigger` log line.
- Fix: `src/engine/network/NetPuppet.cpp` only; `build_check.bat` green (`BUILD+SELFCHECK OK`).

## Bug 6: new match starts with 3 green shells orbiting a player

- Status: fixed, untested
- Expected: fresh Battle spawns show no held/orbiting items; a player gets items only from item boxes.
- Actual: right at match start one player has a triple-green-shell orbit around them.
- Minimal code area: `NetSession.cpp` `ResetBattleResult()` (fresh-race seam) + `mItemEvents` queue lifetime.
- Cause: `NetSession::mItemEvents` was cleared only in `Leave()`. Late `Equip`/`Use` packets queued in the gap between the previous race's end and the lobby re-entry survived the next `StartRace`/`HandleStart` and were replayed by `NetPuppet::ApplyRemoteItems` on the fresh race: `Equip` called `SpawnHeldReplica(ev.itemId, pid)` -> a triple-shell parent orbiting a kart at match start.
- Attempts:
  1. Added `mItemEvents.clear()` to `ResetBattleResult()`, the shared fresh-race seam already invoked on host arm (ArmRaceHost), guest Start (HandleStart), Leave and mode flip - both machines purge stale item events at race start.
- Fix: `src/engine/network/NetSession.cpp` only; `build_check.bat` green (`BUILD+SELFCHECK OK`).

## Execution order (round 2)
1. Bug 4 only -> `build_check.bat` -> update this MD.
2. Bug 5 only -> `build_check.bat` -> update this MD.
3. Bug 6 only -> `build_check.bat` -> update this MD.
4. Final: changed-file list, no commit.

---

## Bugs (verbatim, owner order 2026-12-19, round 3)

1. "battle hit log on the client shouldn't be toggable. it is a server setting, the host sets it"
2. "if i bump into somebody with high speed and weight the other player loses a balloon but it doesn't show in the hit feed (should be like \"player hit player with bump\")"
3. "show if players hit themself with items"

---

## Bug 7: Battle hit log must be a host/server setting, not client-togglable

- Status: fixed, untested
- Expected: only the host controls whether the Battle hit log is on; a client must not be able to toggle it (nor see a toggle that has no effect on the session).
- Actual: the "Show Battle hit log" checkbox is shown to host and guest alike as a pure local display preference (`gMultiplayer.BattleHitFeed`), so a client can toggle it.
- Minimal code area: `MultiplayerWindow.cpp` checkbox visibility + host authority, and the `gMultiplayer.BattleHitFeed` gate used by `NetOverlay.cpp` and `NetPuppet.cpp` banner emit.
- Cause: `gMultiplayer.BattleHitFeed` was a local display CVar with no wire propagation and no role check; the Multiplayer window let any machine flip it, so a guest could toggle a server-side Battle setting only its own screen saw.
- Attempts:
  1. Protocol 26 -> 27: added `battleHitLog` byte to `LobbyPayload` and `StartPayload` (serialized/deserialized, appended at the end so old aggregate initialisers stay valid), stamped by the host on `SendLobbySnapshot`, `ArmRaceHost` and the mid-race Takeover replay.
  2. `NetSession::HandleLobby`/`HandleStart` adopt the host's byte into `gMultiplayer.BattleHitFeed` (CVarSave) so guests mirror the host setting; added `NetSession::BattleHitLog()`/`SetBattleHitLog()` (host/offline only: a client call no-ops; host writes the CVar and rebroadcasts the Lobby snapshot).
  3. Multiplayer window checkbox: editable only when role != Client, otherwise `BeginDisabled(true)` with a "set by the host" tooltip; click calls `net.SetBattleHitLog`.
  4. Self-check: asserts `kProtocolVersion >= 27` and `battleHitLog` round-trip on both Start and Lobby payloads (zero-init stays 0/off).
- Fix: `src/engine/network/NetProtocol.h`, `src/engine/network/NetSession.h`, `src/engine/network/NetSession.cpp`, `src/port/ui/MultiplayerWindow.cpp`, `tests/net_selfcheck.cpp`; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Bug 8: high-speed bump pops a balloon but shows nothing in the hit feed

- Status: fixed, untested
- Expected: a bump that pops a balloon appears in the hit feed like "X hit Y with a bump".
- Actual: bumping at high speed/weight pops the victim's balloon but no banner/hit-count entry is produced.
- Minimal code area: kart-contact bump (`func_802903D8` / KartBump path), balloon-pop on bump effect, BattleHit feed causes.
- Cause: the hard-bump spinout is `func_8002B9CC` (player_controller.c) -> `func_8008C73C` -> spinout -> `func_8008C9EC` whose completion calls `pop_player_balloon` in Battle. That path never called `NetReportBattleHit` (only item/star/ghost contacts did), so the balloon pop had no feed cause/banner. There was also no record of WHO the kart bumped.
- Attempts:
  1. Added cause `kBattleHitBump = 13` (`NetProtocol.h`, mirrored `NET_BATTLE_HIT_BUMP` in `race_logic.h`; wording "a bump" in `BattleHitCauseWord`; `BattleHitTrigger` returns 0 since the victim owner spins out locally).
  2. Recorded the contact partner per playerId in `func_802903D8`'s bump branches (`gBattleBumpPartnerPid[]`, cleared to -1 at the top of `func_909F0` each tick so no stale partner survives a tick with no contact).
  3. In `func_8002B9CC` both damage thresholds (>=6.5 and >=4.2) emit `NetReportBattleHit(partnerPid, arg1, NET_BATTLE_HIT_BUMP)` in Battle before `func_8008C73C` spins the kart out; shared `HitPairOpen` window dedupes if both machines see the contact.
  4. Self-check asserts `kBattleHitBump == 13`.
- Fix: `src/engine/network/NetProtocol.h`, `src/racing/race_logic.h`, `src/racing/race_logic.c`, `src/player_controller.c`, `src/engine/network/NetPuppet.cpp`, `tests/net_selfcheck.cpp`; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Bug 9: self-hits with items must show in the hit feed

- Status: fixed, untested
- Expected: if a player hits themselves with their own item (e.g. their own shell/banana/fake box), the hit feed shows it.
- Actual: self-hits are silently dropped (`NetReportBattleHit` rejects attackerPid == victimPid; `ApplyBattleHit` rejects attackerSlot == victimSlot), so nothing appears/counts.
- Minimal code area: `NetReportBattleHit` gate + `ApplyBattleHit` validation; wording helper (`BattleHitCauseWord` / `BattleSlotDisplayName`) and the exact self-hit wording.
- Cause: self-hits (attackerPid == victimPid) were rejected at four gates: `NetReportBattleHit` input validation, `ApplyBattleHit` pair validation, `HandleEventPacket` host relay `p.slot == p.targetSlot`, and `HitPairOpen` delegating to `KartBumpWindowOpen` which returns false for a == b. The vanilla collision sites already call `NetReportBattleHit(ownerPid, playerPid, itemCause)` for own bananas/fake boxes/shells, so the rejection swallowed the self-hit entirely.
- Attempts:
  1. `NetReportBattleHit`: dropped the `attackerPid == victimPid` / `attackerSlot == victimSlot` rejects (range only); `ApplyBattleHit`: same; `HandleEventPacket` BattleHit: dropped `p.slot == p.targetSlot`; `HitPairOpen`: handles a == b on the diagonal cell of the same per-cause window with the same expiry rule.
  2. Wording: when attackerSlot == victimSlot the banner reads "X hit themselves with <cause>" (new `BattleHitCauseWord`/`BattleSlotDisplayName` path), others keep "X hit Y with <cause>".
- Fix: `src/engine/network/NetPuppet.cpp`, `src/engine/network/NetSession.cpp`; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Execution order (round 3)
1. Bug 7 only -> `build_check.bat` -> update this MD.
2. Bug 8 only -> `build_check.bat` -> update this MD.
3. Bug 9 only -> `build_check.bat` -> update this MD.
4. Final: changed-file list, no commit.

---

## Bugs (verbatim, owner order 2026-12-19, round 4)

1. "only show \"hit themselves\" if they actually lose a balloon. if you have a star active, you won't get hit."
1a. "in the test, both players speed bumped into each other and only 1 message, but also only one hit was registered (instead of two, if both lose a balloon)."
2. "the feed in the top right, is it possible if two events happen at the same time, they get overwritten? if so, make a feed that adds the new event below the old event, if that is still active."
3. "don't show lap 1/3 this is no longer a race game in bomb mode"

---

## Bug 10: self-hit banner must require an actual balloon loss (Star/Boo immune)

- Status: fixed, untested
- Expected: "X hit themselves with <item>" only when the kart actually loses a balloon; a Star (or Boo) kart that takes no damage produces no self-hit line.
- Actual: the self-hit banner is emitted on the collision attempt, even when the kart has STAR_EFFECT and loses no balloon.
- Minimal code area: `NetPuppet.cpp` `ApplyBattleHit`/banner emit + receipt trigger; `actors.c` collision emit gates.
- Cause: `NetReportBattleHit` emitted on collision resolution regardless of immunity; vanilla masks the hit triggers in `apply_triggers` while `STAR_EFFECT` (0x200) or `BOO_EFFECT` (0x80000000) is set, so the kart lost no balloon but the feed still showed/counted the hit.
- Attempts:
  1. `NetReportBattleHit`: early return when `gPlayers[victimPid].effects & (STAR_EFFECT | BOO_EFFECT)` (victim's mirrored effects bits are valid on puppets too, so attacker-side emits see the same immunity).
  2. `ApplyRemoteItems` BattleHit receipt: same guard against the local victim (`continue` before the trigger push and `ApplyBattleHit`) because the emitter's puppet view may miss a Star/Boo that just started.
- Fix: `src/engine/network/NetPuppet.cpp` only; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Bug 11: both karts speed-bump -> only 1 banner and 1 hit registered (expected 2)

- Status: fixed, untested
- Expected: when two karts hard-bump each other and BOTH lose a balloon, both hits appear/count ("X hit Y with a bump" and "Y hit X with a bump").
- Actual: only one message and one hit count.
- Minimal code area: `player_controller.c` `func_8002B9CC` bump emits + `NetPuppet.cpp` `HitPairOpen`/`HitPairMark` window (unordered pair dedupes the reverse hit).
- Cause: `HitPairOpen` delegated to `KartBumpWindowOpen` and `HitPairMark` swapped `a`/`b` to an unordered cell, so a mutual speed bump (both karts spin out; each owner machine emits its own direction `(A,B)` and `(B,A)`) collapsed into ONE cell - each machine's own emit marked it and the peer's reverse-direction relay was seen as "duplicate detection" and dropped.
- Attempts:
  1. Made the window ORDERED (attacker, victim) instead of unordered: `HitPairOpen` reads `sHitFiredTick[cause][a][b]` with the same expiry rule (wrap for expired), `HitPairMark` stores without swapping. Same hit from either machine still carries the same ordered pair (semantic attacker/victim) so dedupe holds; the two directions of a mutual bump are distinct cells and both count. Self-hits (a == b) fall on the diagonal cell naturally.
- Fix: `src/engine/network/NetPuppet.cpp` only; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Bug 12: two simultaneous events in the top-right feed overwrite each other

- Status: fixed, untested
- Expected: a feed stack that appends the new event below old ones while they are still active (no overwrite when two events land in the same frame).
- Actual: if two events happen at the same time, the newer replaces the older (only one line visible).
- Minimal code area: `NetOverlay.cpp` `DrawFeedBanners`/`NetFeed` stack ordering or keying; `NetPuppet.cpp` banner push order.
- Cause: `NetFeed::mLines` is an oldest-first deque, `Push` appends, `DrawFeedBanners` stacks oldest top -> newest below (not overwritten), BUT `kMaxLines` was 4: a rapid Battle burst (simultaneous hits/bumps) evicted the oldest still-active line the moment a 5th arrived, and `Prune()` only runs while the overlay is visible, so a burst could drop live events. The single-message case in the test was actually Bug 11's unordered window collapsing the two directions into one emit.
- Attempts:
  1. Raised `NetFeed::kMaxLines` 4 -> 8 so a simultaneous burst fills the cap before any live line is evicted; expiry still trims on lifetime (oldest first).
  2. Self-check pins the stack contract: two same-frame `Announce`s both stay (front oldest, back newest, equal bornMs), 8-line fill keeps the oldest, the 9th evicts only the oldest.
- Fix: `src/engine/network/NetFeed.h`, `tests/net_selfcheck.cpp`; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Bug 13: lap 1/3 shown in Battle mode (not a race game)

- Status: fixed, untested
- Expected: no lap counter in Battle mode.
- Actual: the HUD still shows "lap 1/3" in a Battle.
- Minimal code area: lap HUD draw in `code_80057C60.c`/`render_courses.c` (Battle gate).
- Cause: net Battle runs SCREEN_MODE_1P -> `func_80058F78` (code_80057C60.c) which calls `draw_simplified_lap_count(PLAYER_ONE)` unconditionally; the 3P/4P path (`render_hud_lap_3p_4p`) already gates `gModeSelection != BATTLE`, the 1P/simplified paths and `draw_lap_count` did not.
- Attempts:
  1. Gated the shared draw functions in `render_objects.c`: `draw_simplified_lap_count` and `draw_lap_count` early-return when `gModeSelection == BATTLE`, covering every screen-mode caller (1P net Battle and the 2P paths).
- Fix: `src/render_objects.c` only; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Execution order (round 4)
1. Bug 10 only -> `build_check.bat` -> update this MD.
2. Bug 11 only -> `build_check.bat` -> update this MD.
3. Bug 12 only -> `build_check.bat` -> update this MD.
4. Bug 13 only -> `build_check.bat` -> update this MD.
5. Final: changed-file list, no commit.

**Owner confirmation (round 4):** bug 10 works (no kill feed under star), bug 11 works (both lose a balloon and the hit event counts), bug 12 solved, bug 13 fixed (no laps). Bugs 10-13 marked fixed, owner-confirmed.

---

## Bugs (verbatim, owner order 2026-12-19, round 5)

1. "the player who is dead is no longer shown on the ranking list, he should remain there just marked as \"ghost\" or when the ghost died as \"dead\""
2. "after a player wins, wait a few seconds and then show a big messages - Playname WINS - then wait a few seconds before going back to the menu."

---

## Bug 14: dead/ghost player disappears from the Battle ranking list

- Status: fixed, untested
- Expected: an eliminated kart stays on the Battle balloon board, labelled "ghost" while it has balloons (ghost bomb state) and "dead" once the ghost dies / all balloons are gone - no row is dropped.
- Actual: a dead player is no longer shown on the ranking list.
- Minimal code area: `NetOverlay.cpp` `DrawBattleLiveBox` row collection/status badge (currently a single red "OUT"/alive badge; need a ghost/dead state from the engine/snapshot balloons+ghost flags).
- Cause: `DrawBattleLiveBox` built rows only from `PLAYER_EXISTS` karts. When a kart loses its last balloon its ghost bomb is roaming (`PLAYER_CINEMATIC_MODE` = eliminated, `PLAYER_UNKNOWN_0x40` = ghost, `PLAYER_EXISTS` still set) - then when the ghost detonates, `func_8008FC1C` overwrites the type to `PLAYER_HUMAN | PLAYER_START_SEQUENCE | PLAYER_CPU` (clearing `PLAYER_EXISTS`) and `DrainBattleGhost` mirrors that on peers, so the row vanished entirely.
- Attempts:
  1. Added `BattleParticipants sBattlePart` (remembered per `StartSeq`, reset on a fresh Battle) so a row survives the `PLAYER_EXISTS` clear; added `BattleRowStatus` (alive/ghost/dead) and `status` on `BattleRow`.
  2. `DrawBattleLiveBox`: row collected from the remembered participant list; status = DEAD when `PLAYER_EXISTS` cleared, GHOST when eliminated (`balloons < 0`) but present, else ALIVE; sorted alive (balloons desc) then ghost then dead, stable by playerId. Badge text now "GHOST"/"DEAD" (violet/dark-red backgrounds), width sized to fit the labels.
- Fix: `src/port/ui/NetOverlay.cpp` only; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Bug 15: winner ceremony - wait, big "Playername WINS", then wait, then back to menu

- Status: fixed, untested
- Expected: after a Battle is won, hold a few seconds, show a big "Playername WINS" message, hold a few seconds more, then return to the menu.
- Actual: the winner flow shows the small result board (or returns to the menu) without a big winner message / timed hold.
- Minimal code area: Battle end flow (`NetPuppet.cpp` `TickBattle`/`mBattleDone`, `NetOverlay.cpp` `DrawBattleBoard`, `race_logic.c` exit seam) - add a timed ceremony state before the exit to lobby/menu.
- Cause: `ApplyBattleOver` set `mBattleExitToLobby = true` immediately on BattleOver receipt, so `ConsumeBattleExitToLobby` flipped the scene to the menu on the very next frame - no staged wait or big winner message existed. The engine's vanilla Battle finish (`func_8028E438` -> `func_80092604`) also queued the stock "BATTLE RANKING" menu item, which would have painted over any ceremony.
- Attempts:
  1. `NetProtocol.h`: pure ceremony constants/helpers - `kBattleWinLeadMs 2500`, `kBattleWinShowMs 3500`, `kBattleWinTailMs 2500`, `BattleWinBannerWindow(elapsed)`, `BattleWinExitWindow(elapsed)` (pinned in self-check).
  2. `NetSession`: `ApplyBattleOver` stamps `mBattleWinMs = NowMs()`; `ConsumeBattleExitToLobby` now refuses to flip while `!BattleWinExitWindow(elapsed)` (wait -> banner -> wait -> menu/lobby); `BattleWinBannerActive()` reports the banner window; `ResetBattleResult` zeroes `mBattleWinMs`.
  3. `race_logic.c`: skip the vanilla `func_80092604()` (BATTLE RANKING item) when `NetplaySessionActive()` so the stock board never paints over the ceremony; offline Battle unchanged.
  4. `NetOverlay.cpp`: big centred `DrawBattleWinBanner` ("<PlayerName> WINS", ~2.4x window-scaled font, dark pill + gold border) drawn on the foreground list while the banner window is active, independent of the overlay toggle.
- Fix: `src/engine/network/NetProtocol.h`, `src/engine/network/NetSession.h`, `src/engine/network/NetSession.cpp`, `src/racing/race_logic.c`, `src/port/ui/NetOverlay.cpp`, `tests/net_selfcheck.cpp`; `build_check.bat` green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Execution order (round 5)
1. Bug 14 only -> `build_check.bat` -> update this MD.
2. Bug 15 only -> `build_check.bat` -> update this MD.
3. Final: changed-file list, no commit.

---

## Bugs (verbatim, owner order 2026-12-19, round 6)

1. "ok don't say \"Mario WINS\" just say the players name."
2. "also there is an original n64 ingame score screen for battle, a list of all players with their respective rank (who died first to the one who is still alive). first place looks happy and the other look sad. they are listed with with their portrait of their kart. how could we activate this? i'm sure it is in the code."

---

## Bug 16: win banner shows character name ("Mario WINS") instead of the player's name

- Status: blocked / ABORTED on owner order 2026-12-19 23:11 (no code change made; only intake + investigation done)
- Expected: the big win banner names the human PLAYER (their roster name), not the character ("Mario WINS" must not appear for a human winner).
- Actual: banner reads "<character> WINS" / "Mario WINS" (falls back to the character name).
- Minimal code area: `NetOverlay.cpp` `DrawBattleWinBanner` winner-name selection (`net.Slot(winnerSlot).name` vs `kCharacterNames`).
- Findings from the 23:54 test logs (no further search needed):
  - Host log: `Start role=1 mode=1 mask=03 cpus=1` -> 3 karts: slot 0 host, slot 1 client, slot 2 = unclaimed CPU-filler row (no roster slot).
  - `BattleOver applied winnerSlot=2 elimCount=2` on BOTH machines -> the CPU filler kart won that test.
  - `DrawBattleWinBanner` already uses `net.Slot(winnerSlot).name` when `s.used` (human winner shows their name), but for an unclaimed slot it falls back to `kCharacterNames[s.character]` -> "Mario WINS". So the observed "Mario WINS" is the filler-kart fallback, not a human-name bug.
  - Needed decision: what to show when a CPU filler wins (e.g. "CPU Mario" like `BattleSlotDisplayName` in NetPuppet.cpp), and confirm human winners show the roster name. Also check whether a filler winning is expected (cpus=1 filler survived both humans).
- Attempts: (none - aborted before any edit)
- Fix: (pending; planned edit is one name-selection branch in `NetOverlay.cpp` `DrawBattleWinBanner`)

## Request R1: activate the original N64 Battle score screen (portraits + happy/sad ranks)

- Status: implemented, build green; manual LAN verification pending (2026-12-19)
- Owner decision: adapt the original portrait and happy/sad visuals into an eight-player, elimination-ranked net results screen using the existing result payload; leave offline behavior unchanged.
- Asked: "how could we activate this? i'm sure it is in the code." - the original N64 ingame Battle score screen: all players listed by rank (died first .. survivor), first place happy, others sad, each with the kart portrait.
- Findings:
  - Vanilla Battle finish is `func_8028E438` (`src/racing/race_logic.c`) -> `func_80092604()` adds `MENU_ITEM_TYPE_0B0` ("BATTLE RANKING"). The netplay suppression is the explicit `!NetplaySessionActive()` guard at `race_logic.c:247`.
  - `func_800ACC50` (`src/menu_items.c:11653`) adds portrait items `MENU_ITEM_TYPE_0B1+i` from `gPlayerCount`; portrait loading/rendering uses `gCharacterSelections[type - MENU_ITEM_TYPE_0B1]`. In Battle, every portrait except `gPlayerWinningIndex` selects the defeat/sad animation; the winner selects the happy/celebrating animation.
  - The stock screen is four-player-only: `func_800A638C` has layout branches only for `gPlayerCount` 2, 3, and 4; the portrait enum has `0B1` through `0B4`; `gCharacterSelections` is declared with four entries in `src/menus.c`. Netplay pins `gPlayerCount = gPlayerCountSelection1 = 1` but uses an eight-row field, so simply removing the suppression is not sufficient and would not show the full field.
  - The stock Battle results renderer prints `gWinLoseText` plus the persistent win counters in `gNmiUnknown4`/`gNmiUnknown5`/`gNmiUnknown6`; it does not consume `BattleOverPayload.elimSlots`. Thus the original screen alone does not implement the requested died-first-to-survivor ordering.
  - `func_8028E438` indexes `gScreenContexts[gPlayerWinningIndex]`, but that array has only four entries (`src/code_800029B0.c`). Re-enabling the winner zoom unchanged is unsafe for net rows 4..7.
  - The original eight character portrait textures and happy/sad animation assets are present, so their visuals can be reused even though the stock layout and result data cannot simply be enabled for the net field.
- Design: keep the stock 2..4-player menu path unchanged offline. Replace the current net result text board with an eight-row net-specific presentation that uses the existing `BattleOverPayload` winner/elimination order, original portrait textures, and original happy/sad character animations where the port's rendering APIs permit.
- Implementation:
  - `src/port/ui/NetOverlay.cpp`: the net-only portrait board uses `BattleResultOrder` for winner-first, survival-order rows, preserves captured character IDs and human names, and loads the original celebrate/defeat RGBA16 textures through `Fast3dGui`. The winner uses the settled happy frame; eliminated karts use the sad frame. The board appears after the existing timed winner banner and remains in the lobby until dismissed or the next Battle starts.
  - `src/engine/network/NetProtocol.h`: added pure `BattleResultOrder` with winner/eliminated deduplication and participant fallback; no wire-format or protocol-version change.
  - `src/engine/network/NetPuppet.cpp`: captures each participant's character ID while the race scene is alive so portraits survive scene teardown.
  - `src/engine/network/NetSession.h/.cpp`: stores and resets the captured character IDs and exposes the existing result timestamp; no network payload change.
  - `tests/net_selfcheck.cpp`: pins normal, truncated-payload, and all-eliminated ordering through `BattleResultOrder`.
  - `build_check.bat`: `BUILD+SELFCHECK OK`, `battle protocol ok`, `ALL NET SELF-CHECKS PASSED`.
- Tasks:
  - [x] R1.1 Inspect and reuse the original portrait/animation rendering path; record any port-specific constraints.
  - [x] R1.2 Implement the net-only eight-row results presentation and slot/character mapping.
  - [x] R1.3 Run `build_check.bat`, inspect the result, and update verification status.
- Next: Manual two-rig Battle verification: winner happy portrait, all eliminated portraits sad, survival ordering, human names and CPU filler characters, no duplicate/empty rows, board after winner banner and in lobby, dismissal and next-Battle reset. Offline Battle remains unchanged and was not manually tested in this pass.
- Changed files: `src/port/ui/NetOverlay.cpp`, `src/engine/network/NetProtocol.h`, `src/engine/network/NetPuppet.cpp`, `src/engine/network/NetSession.cpp`, `src/engine/network/NetSession.h`, `tests/net_selfcheck.cpp`, `plans/bugfixes.md`. No commit.

## Execution order (round 6) - ABORTED by owner 2026-12-19 23:11

1. Bug 16 -> ABORTED before any edit (status blocked; see findings above).
2. R1 -> ABORTED before investigation completed (status blocked).

## Abort summary (round 6)
- No source file was modified this round; only this MD was written (intake + findings).
- Verified state at abort: round 5 fixes (Bugs 14, 15) were built green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`) and are uncommitted in working tree: `NetProtocol.h`, `NetSession.h`, `NetSession.cpp`, `race_logic.c`, `NetOverlay.cpp`, `net_selfcheck.cpp`.
- Root cause found for Bug 16 without code search: test `mask=03 cpus=1`, winnerSlot=2 = unclaimed CPU filler row -> banner fallback to character name ("Mario WINS"). Human winners already print `net.Slot(slot).name`.
- R1 known so far: vanilla Battle results screen = `func_80092604()` -> `MENU_ITEM_TYPE_0B0` "BATTLE RANKING" + `0B1+i` portraits (`menu_items.c`), which was suppressed in net Battle by the Bug 15 fix (`race_logic.c` `if (!NetplaySessionActive())`). Re-enabling that path (or drawing an equivalent overlay board using `gBattleResultCursorSelection` order) is the route.
- Next step: owner decision on Bug 16 wording for CPU-filler winners and whether to re-enable the vanilla 0B0 ranking screen in netplay.

## Bugs (verbatim, owner order 2026-12-19, round 7)

1. "if you detonate as ghost, you may still roam around as an actual ghost. you can no longer explode other karts, you are and actual ghost. (still marked as dead though)"

## Bug 17: post-detonation ghost roaming and markings

- Status: implemented, build green, manual verification pending (not confirmed fixed)
- Owner scope decision: keep the behavior netplay-only; revert the offline detonation path and implement a netplay-specific conversion instead.
- Expected: after a ghost detonates, the player may still roam as an actual ghost; the detonated ghost can no longer explode other karts, and the player remains marked dead.
- Actual: the existing detonation/reset path removes the kart from the field and stops its snapshot stream (see the earlier ghost-bomb lifecycle findings), so the requested roaming post-detonation ghost is not available.
- Minimal code area: ghost detonation/reset, subsequent movement and rendering, and the dead/ghost status marking.
- Cause: `func_8008FC1C` (`src/effects.c:1523`) overwrites `player->type` with `PLAYER_HUMAN | PLAYER_START_SEQUENCE | PLAYER_CPU`, clearing `PLAYER_EXISTS`, `PLAYER_UNKNOWN_0x40`, and the existing ownership/presence state. `try_rendering_player` and the local state provider both require `PLAYER_EXISTS`, so the kart disappears and its snapshots stop. The peer mirror in `NetPuppet::DrainBattleGhost` repeats the same destructive overwrite.
- Attempts:
  1. Changed detonation to preserve `PLAYER_EXISTS` and set `PLAYER_INVISIBLE_OR_BOMB`, and mirrored it using `flags2` bit 2. Review found bit 2 already means an active ghost bomb; this would make peers treat a harmless roaming ghost as a harmful bomb. The HUD status edit was not applied. No build run yet.
  2. Added v28 `flags2` bit 7 for a harmless roaming ghost, preserved `PLAYER_EXISTS`, restored alpha, and mirrored active-bomb versus roaming-ghost state separately. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`). Review found that the old start gate remained and that the translucent/bomb flag also suppresses kart contact. The contact exclusion is consistent with the existing ghost-render state: the detonated ghost is no longer a bomb and cannot detonate other karts; no new contact behavior was added in this attempt.
  3. Cleared `PLAYER_START_SEQUENCE` alongside the active-bomb flag on both owner and peer detonation paths, while preserving `PLAYER_EXISTS` and the other ownership bits. `build_check.bat` was green, but review found this also changed offline Battle behavior.
  4. Owner selected netplay-only behavior. Restored the original offline branch in `func_8008FC1C`; the roaming-ghost conversion now runs only when `NetplaySessionActive()` is true. Peer mirroring and v28 `flags2` bit 7 remain netplay-only. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: netplay-only conversion is implemented; offline detonation remains unchanged. Behavior is not confirmed fixed until a two-rig test verifies roaming, no further detonations, snapshots, and the DEAD marking.

### Execution order (round 7)

1. Bug 17 only: inspect the minimal detonation/movement path, fix it, run `build_check.bat`, update this plan with cause/attempt/fix/status, then report.

---

## Bugs (verbatim, owner order 2026-12-19, round 8)

1. "there should be some transition time, first a bomb, big explosion, smoke, then turn into ghost kart."
2. "they can no longer pick up items or shoot item"
3. "they no longer drive over bananas or other obstacles. treat them as ghost like if they have the ghost item (except they are slightly visble to other players, less than now)"

## Bug 18: delayed bomb-to-ghost transition

- Status: implemented, build green, visual verification pending
- Expected: after detonation, show the bomb, a big explosion and smoke for a transition period before becoming the roaming ghost kart.
- Actual: the netplay-only conversion changed directly to the translucent ghost kart without the requested transition.
- Cause: `func_8008FC1C` immediately cleared the active bomb/effect state and announced the reset, leaving no bomb/explosion phase or transition timer.
- Attempts:
  1. Added only the explosion graphic and a timer value; review confirmed this did not delay the conversion. No build run.
  2. Added a shared 18-frame owner/peer transition and reset seams. Fixed a missing session declaration and incorrect `PlayerIdForSlot` arguments in the completion helper.
  3. Kept the bomb visible during the transition, added the existing explosion graphic and smoke particle, and added a transition-active contact guard. Added the missing `func_80056A40` declaration.
- Fix: netplay-only 18-frame bomb/explosion/smoke transition on owner and peers. Offline detonation remains unchanged. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`). Visual confirmation is still required.

## Bug 19: detonated ghosts can still use items

- Status: implemented, build green, verification pending
- Expected: after detonation, the ghost kart can no longer pick up items or shoot items.
- Cause: the roaming-ghost conversion cleared the active bomb/cinematic bits used by `prevent_item_use`, and the item-box branches had no detonated-ghost check.
- Attempts:
  1. Added netplay-only eliminated/translucent ghost checks to `prevent_item_use` and item-box collision handling.
  2. Final shared-path review covered direct `player_use_item` callers and the separate puppet item-box branch; added guards at those consumption boundaries.
- Fix: netplay-only item-use and pickup restrictions are implemented. `build_check.bat` is green. Manual verification is still required.

## Bug 20: detonated ghosts collide with bananas and obstacles

- Status: implemented, build green, verification pending
- Expected: after detonation, ghosts do not drive over bananas or other obstacles, behaving like a ghost item while remaining slightly visible to other players (less visible than now).
- Cause: detonated ghosts still entered ordinary item/obstacle collision branches, and their remote render alpha was not reduced.
- Attempts:
  1. Added a netplay-only detonated-ghost check to actor collision handling and reduced remote alpha in the ghost renderer and peer mirror. Replaced a C++ header in the C renderer with the existing C netplay bridge; `build_check.bat` is green.
  2. Final shared-path review moved the guard before `CM_ActorCollision`, covered the separate puppet item-box branch, and guarded direct item-use callers.
- Fix: netplay-only ghost collision, item-use/pickup restrictions, and reduced remote visibility are implemented. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`). Manual verification is still required.

### Next step

Manual two-rig Battle verification for the transition, item restrictions, intangible obstacles, and reduced remote visibility. No commit has been created.

---

## Bugs (verbatim, owner order 2026-12-20, round 9)

1. "if a bomb ghost hits a target, there needs to be a stumbling effect. both should launch into the her, and after that the transition to ghost starts."
2. "also the ghost of a player should be even less visible, and their name tag above them should be transparent aswell (maybe even show a dead or ghost icon)"

## Bug 21: bomb-ghost hit reaction and delayed transition

- Status: implemented, build green, visual verification pending
- Complaint: round 9 item 1, verbatim above. "launch into the her" is interpreted as "launch into the air".
- Expected: a bomb ghost hitting a target produces a stumbling/tumble reaction, both karts launch into the air, and only afterward does the bomb-to-ghost transition begin.
- Actual: the target receives `VERTICAL_TUMBLE_TRIGGER`, but the bomb owner calls `func_8008FC1C` immediately and does not give the bomb its own tumble. The transition therefore starts before the requested mutual launch reaction.
- Minimal code area: ghost-bomb contact in `func_802903D8`, the existing vertical-tumble trigger, and the shared transition countdown in `NetPuppet`.
- Cause: `race_logic.c` sets the target's tumble trigger but only detonates the bomb; `NetPuppet::BeginBattleGhostTransition` starts the explosion/smoke immediately. No mutual bomb launch or hit-reaction delay exists.
- Attempts:
  1. Set the bomb owner's own `VERTICAL_TUMBLE_TRIGGER` alongside the existing target trigger in both operand orders, and added an 18-frame hit-reaction delay before the existing 18-frame explosion/smoke phase. `build_check.bat` was green, but review found that the snapshot did not mirror the vertical-tumble/explosion-crash effect and puppet-side triggers could be cleared immediately.
  2. Added protocol v29 `StatePayload.battleEffect`, mirrored `UNKNOWN_EFFECT_0x1000000` to peers, included it in the puppet tumble-state mask, and removed the puppet-side trigger injection. The owner still queues the mutual trigger; peers now receive the launch effect through snapshots. The 18-frame hit-reaction delay remains before explosion/smoke. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: mutual tumble/launch is implemented for owner and peers, followed by the existing explosion/smoke-to-ghost transition. Build and protocol self-checks pass. Visual two-rig confirmation is still required.

## Bug 22: ghost visibility

- Status: implemented, build green, visual verification pending
- Complaint: round 9 item 2, first clause, verbatim above.
- Expected: a detonated player ghost is even less visible than the current reduced-alpha ghost.
- Actual: the current reduced-alpha ghost remains too visible on other players' screens.
- Minimal code area: ghost rendering alpha and the network puppet mirror in `src/render_player.c` and `src/engine/network/NetPuppet.cpp`.
- Cause: both the ghost renderer and puppet alpha mirror used `ALPHA_BOO_EFFECT` (0x60), which was too bright for the requested further reduction.
- Attempts:
  1. Lowered only the detonated netplay ghost's remote alpha to 0x30 in the ghost renderer and puppet mirror. Active bombs, ordinary karts, and the owner's local kart are unchanged. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: reduced remote ghost visibility is implemented. Visual confirmation on another player's screen is still required.

## Bug 23: name-tag transparency and status icon

- Status: implemented, build green, visual verification pending
- Complaint: round 9 item 2, second clause, verbatim above.
- Expected: the name tag above a ghost is transparent, optionally with a dead/ghost icon.
- Actual: overhead name tags remain opaque and have no dead/ghost status presentation.
- Minimal code area: overhead name-tag rendering and existing dead/ghost status presentation in the text/name-tag and overlay code.
- Cause: `AText::FollowPlayer` tracks position but does not change name-tag alpha/status for detonated ghosts. The existing vertex colors already support transparency, and the Battle HUD already defines `DEAD` for the detonated state.
- Attempts:
  1. Added a netplay-only detonated-ghost branch to `AText::FollowPlayer`: transparent vertex alpha and a `[DEAD]` text suffix using the existing `AText` renderer. This is a text status label, not a new icon system. The first build failed on the missing `gPlayerBalloonCount` declaration; added the existing extern declaration and reran the build. Review found that repeated `FollowPlayer` calls could append the suffix more than once and that brackets may not be supported by the text glyphs.
  2. Changed the suffix to glyph-supported ` DEAD` and made it idempotent: it is appended only when absent and within the existing 20-character budget. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: detonated ghost name tags are transparent and have an idempotent `DEAD` text status suffix. Build and protocol self-checks pass. Visual confirmation on another player's screen is still required.

### Execution order (round 9)

1. Bug 21 only: trace the existing ghost-hit tumble/launch and transition path, implement the smallest compatible sequence, run `build_check.bat`, update this plan, then move to Bug 22.
2. Bug 22 only: reduce the detonated ghost's visibility further, run `build_check.bat`, update this plan, then move to Bug 23.
3. Bug 23 only: make the ghost name tag transparent and add a dead/ghost status icon if the existing presentation supports it, run `build_check.bat`, update this plan, then report.

---

## Bugs (verbatim, owner order 2026-12-20, round 10)

1. "the player first turns into "BOMB" and that should be represented in the ranking box, now it is "GHOST" which is wrong."
2. "if a player turns into a bomb - say in the hit feed that "playerx killed playery with green shell""
3. "while you're at it, the playername above the bomb should oscilate from yellow to red "
4. "the player name above the ghost should be very transparent"

## Bug 24: ranking box labels the active bomb as GHOST

- Status: implemented, build green, visual verification pending
- Cause: `DrawBattleLiveBox` assigned every eliminated kart to `kBattleGhost`, and the badge only printed `GHOST`/`DEAD`. There was no distinct active-bomb state.
- Attempts:
  1. Added `kBattleBomb` between alive and detonated ghost statuses. Active `PLAYER_UNKNOWN_0x40` now labels `BOMB`, detonated ghosts remain `GHOST`/`DEAD`, and badge sizing includes `BOMB`. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: active bombs are distinct in the ranking box. Manual visual confirmation is still required.

## Bug 25: hit feed does not announce the kill when the bomb forms

- Status: implemented, build green, visual verification pending
- Cause: `ApplyBattleHit` always announced `hit`, even for the hit that removed the victim’s last balloon and caused the bomb formation.
- Attempts:
  1. Changed the shared feed wording to use `killed` when the victim’s balloon count is `<= 0`, while earlier hits still use `hit`. The existing attacker, victim names, and cause word are preserved. The first build failed because `PlayerIdForSlot` is declared later in the file; replaced it with the class’s existing `SlotToPlayerId` helper. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: the final-balloon hit now announces `killed` with the existing player names and cause. Manual visual confirmation is still required.

## Bug 26: bomb name tag does not oscillate yellow to red

- Status: implemented, build green, visual verification pending
- Cause: `AText::FollowPlayer` only changed detonated-ghost transparency; active-bomb name tags kept their normal color and did not oscillate.
- Attempts:
  1. Added a netplay-only active-bomb branch using the existing vertex colors and `gGlobalTimer`. Review found the first formula produced red-to-black rather than yellow-to-red and did not reliably update generated glyph vertices.
  2. Corrected the pulse to `r=255`, `g=255*(1-pulse)`, `b=0`, disabled the unrelated color animation, and call `SetupVtx` to apply the updated colors/alphas without regenerating textures. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: the active-bomb name tag now pulses from yellow to red. Manual visual confirmation is still required.
- Complaint: round 10 item 3, verbatim above.
- Expected: the name above a bomb oscillates between yellow and red.
- Actual: the requested bomb name-tag color oscillation is not implemented.
- Minimal code area: overhead name-tag color updates in `src/engine/actors/Text.cpp` and `src/engine/network/NetPuppet.cpp`.
- Attempts: none yet.
- Fix: pending.

## Bug 27: ghost name tag is not very transparent

- Status: implemented, build green, visual verification pending
- Expected: the name above a detonated ghost is very transparent.
- Actual: the previous alpha of `0x50` was still too visible for the requested very-transparent appearance.
- Minimal code area: detonated-ghost name-tag alpha in `AText::FollowPlayer` (`src/engine/actors/Text.cpp`).
- Attempts:
  1. Lowered the detonated-ghost name-tag alpha from `0x50` to `0x20` and kept the idempotent `DEAD` suffix and existing vertex-color update. The active-bomb yellow-to-red pulse is unchanged. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: the detonated-ghost name tag is now very transparent. Manual visual confirmation is still required.

### Execution order (round 10)

1. Bug 24 only: correct the active-bomb ranking label, run `build_check.bat`, update this plan, then move to Bug 25.
2. Bug 25 only: add the requested kill/death hit-feed message, run `build_check.bat`, update this plan, then move to Bug 26.
3. Bug 26 only: implement the yellow-to-red bomb name-tag oscillation, run `build_check.bat`, update this plan, then move to Bug 27.
4. Bug 27 only: make the ghost name tag very transparent, run `build_check.bat`, update this plan, then report.

---

## Bugs (verbatim, owner order 2026-12-20, round 11)

1. "what if the player nametags have their respective colors just like in the ranking  board, like LUIGI is GREEN and MARIO is RED."
2. "the \"DEAD\" players should be black in name color"

## Bug 28: name tags should use character colors

- Status: implemented, build green, visual verification pending
- Cause: overhead name tags did not use the ranking board's character identity palette.
- Attempts:
  1. Reused `SK::Net::kCharacterColors` in `AText::FollowPlayer` for valid netplay character IDs and called `SetupVtx` to apply RGB changes to existing glyphs. Bomb pulse and ghost transparency remain separate overrides. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: overhead names now use the ranking board’s character colors. Manual visual confirmation is still required.

## Bug 29: dead players should have black name color

- Status: implemented, build green, visual verification pending
- Expected: players marked `DEAD` have black name color.
- Actual: the detonated-ghost name tag used its character color with reduced alpha instead of black RGB.
- Minimal code area: detonated-ghost name-tag RGB in `src/engine/actors/Text.cpp`.
- Attempts:
  1. Set the detonated-ghost name-tag RGB to black while preserving the very-transparent `0x20` alpha and idempotent `DEAD` suffix. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: `DEAD` names now use black RGB with very-transparent alpha. Manual visual confirmation is still required.

### Execution order (round 11)

1. Bug 28 only: use the existing ranking-board character colors for overhead name tags, run `build_check.bat`, update this plan, then move to Bug 29.
2. Bug 29 only: make `DEAD` player name tags black, run `build_check.bat`, update this plan, then report.

---


## Source: plans/bugfix-battle-results-visibility.md (merged)

# Bugfix: Battle result screen not visible / vanilla score screen existence

## Complaints (verbatim, owner order 2026-12-20)

1. "it changed nothing. is that even there? i'm fine if it is impossible to get the vanilla battle score screen"

## Bug 30: top-4 and remaining-player changes are not visible

- Status: investigated, no code defect found; owner accepted that vanilla activation is not required
- Complaint: the owner reports that the previous top-4/remaining-player changes produced no visible change, and asks whether the vanilla Battle score screen exists at all.
- Expected: the current source should produce a visible top-4 result screen and a post-match menu for ranks 5–8; if the vanilla score screen cannot be activated, the limitation should be identified precisely.
- Actual: no visible change was observed by the owner. Source inspection confirms that the top-4 cap and ranks-5–8 menu code exist in `src/port/ui/NetOverlay.cpp` and `src/port/ui/MultiplayerWindow.cpp`.
- Minimal code area: Battle result activation, result-board rendering, and post-match menu rendering.
- Attempts:
  1. Traced `Gui::DrawMenu()` in `libultraship/src/ship/window/gui/Gui.cpp`: it calls `windowIter.second->Draw()` for every registered window. `NetOverlayWindow` is registered in `src/port/ui/ImguiUI.cpp`, so its custom `Draw()` is invoked.
  2. Traced `BattleOver` activation in `src/engine/network/NetSession.cpp` and the return seam in `src/engine/network/NetPuppet.cpp`: `ApplyBattleOver()` sets `mBattleResultValid`, and `ConsumeBattleExitToLobby()` returns the session to `Lobby` without clearing `mBattleResultValid`.
  3. Verified the built executable is `build/x64/Release/Spaghettify.exe`; the launcher copies that binary into each netplay instance. No executable was present in `x64/Release` or `x64/Debug`.
  4. Confirmed with the owner that every test uses `netplay/classic_pair.bat`; checked the build, host, and client executables: all have the same size and timestamp.
  5. Inspected the actual host and client logs: both contain `BattleOver applied`, `battle portrait board open ... rows=3`, and `battle exit seam`. The test had 3 result rows, so capping at 4 and listing rows 5–8 necessarily changes nothing visible.
- Cause: the result board is present and activated. The observed test simply did not have more than 4 players, so the previous top-4/remaining-player edits had no visible effect. The stock N64 menu is also present, but netplay explicitly suppresses it and its stock layout only supports 2/3/4 players.
- Fix: no further code change is needed for this report. The custom result board and post-match menu are present and active; the vanilla stock menu was not enabled because the owner accepted that it may be impossible to activate it.

## Test setup (owner confirmed)

- The owner always tests through `netplay/classic_pair.bat`, using the self-contained `netplay/host` and `netplay/client` instances.
- `netplay/README.txt` explicitly warns that an apparently missing change often means an instance is still running an older executable; open game windows can lock the executable and make the launcher's sync fail.
- The launcher copies `build/x64/Release/Spaghettify.exe` into each instance before launching. The host/client timestamps must therefore be compared with the build executable before further source changes.

## New requests (verbatim, owner order 2026-12-20)

1. "if only CPU players are left in BATTLE mode, end the game."
2. "if there are less or more than 4 players, MAKE IT WORK SOMEHOW. like the original end screen. with the boxes, the happy frown face. just lower or extend it"

## Bug 31: CPU-only Battle should end the match

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: when only CPU players remain in Battle mode, the match ends instead of continuing with no human driver left.
- Actual: `update_player_battle_status` only ends when one kart or no karts remain alive. If all human participants are eliminated while multiple CPU karts remain, the match continues.
- Minimal code area: host-only Battle-end detection in `NetPuppet::TickBattle`, using the existing lobby `used` flag to distinguish human participants from AI fillers and remote human puppets.
- Cause: the engine's alive/dead count does not include participant ownership, so a CPU-only remainder is not recognized as a completed human match.
- Attempts:
  1. Added `BattleCpuOnlyWinner` to the pure protocol helpers and called it from the host's `TickBattle` before the `RACE_FINISHED` check. It uses lobby `used` flags for human ownership, selects the first living CPU, and enters the existing `func_8028E028`/`HostFinishBattle` result flow. Added self-checks for CPU-only, living-human, all-dead, and absent-kart cases. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: CPU-only Battle termination is implemented with the existing result pipeline. Runtime verification on `classic_pair.bat` is still required.

## Bug 32: adaptive original-style Battle result screen

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 2, verbatim above.
- Expected: for fewer or more than 4 players, show an original-style end screen with portrait boxes and happy/sad faces, adapting its layout vertically instead of assuming exactly 4 players.
- Actual: `DrawBattleBoard` caps the result at `kBattleResultTopRows` (4) and lays rows out as one vertical list. The separate remaining-player menu only helps when there are more than 4, and cannot provide the requested portrait-box result screen for fewer or more players.
- Cause: the result presentation assumes a fixed top-4 list instead of deriving columns and rows from the actual participant count.
- Minimal code area: `DrawBattleBoard`, `BattleResultFace`, and removal of the duplicate remaining-player menu.
- Design: render every result row in a grid with at most four portrait boxes per row. Fewer than four players use fewer columns; five to eight use a second row. Reuse `BattleResultFace` for the existing happy winner and sad eliminated faces and `CharacterColor` for card borders/names. Remove the separate remaining-player menu to avoid duplicate standings.
- Attempts:
  1. Replaced the top-4 cap with an adaptive portrait grid: up to four colored portrait boxes per row, with additional rows for five to eight players. Reused `BattleResultFace` for happy/sad faces and `CharacterColor` for card borders and names. Removed the separate remaining-player menu and its declaration/call to avoid duplicate standings. Review found a zero-result divide-by-zero edge case; added an early return for empty result rows. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: adaptive portrait-grid result screen is implemented. Runtime verification with fewer and greater than four participants is still required.

## New request (verbatim, owner order 2026-12-20)

1. "hmm ok that looks better now, i think it is not possible to get the actual N64 battle end screen here. so lets go with this. you can keep that screen and expand it with stats, like hit count and time alive."

## Bug 33: Battle result cards need hit count and time alive stats

- Status: implemented, build green, runtime verification pending
- Key findings: `NetSession::mBattleHits` already stores hits landed by attacker lobby slot and is reset on a fresh Battle. `NetPuppet::TickBattle` records each kart's first elimination and knows the host's `gCourseTimer`; `BattleOverPayload` currently carries only winner and elimination order, so clients cannot reconstruct exact time-alive after the scene resets. The adaptive cards in `NetOverlay.cpp` currently show rank, portrait, and name only.
- Design: append per-slot hit counts and host-authoritative alive milliseconds to `BattleOverPayload`, bump the wire protocol, copy them into session result state on `ApplyBattleOver`, record elimination time on the host, and use the match-end timer for participants still alive. Render `Hits` and `Alive` on each adaptive card without changing the grid's four-column limit.
- Complaint: new request item 1, verbatim above.
- Expected: keep the adaptive portrait result screen and add each participant's hit count and time alive to the result cards.
- Actual: the adaptive grid shows rank, portrait, and name, but no hit count or time-alive statistic.
- Minimal code area: result-row construction in `src/port/ui/NetOverlay.cpp`, Battle result/session data in `src/engine/network/NetSession.*` and `src/engine/network/NetPuppet.cpp`, and result ordering/timing helpers if needed.
- Attempts:
  1. Bumped the wire protocol to v30 and appended per-slot hit counts and `uint32_t` alive-centiseconds to `BattleOverPayload`. Added session result storage, host collection at elimination/match end, `HostFinishBattle` plumbing, and card text showing `Hits` and `Alive` as `M:SS`. Added protocol round-trip checks for hit count and time-alive. Build failed with C2665 because the formatted stats were passed directly as the draw-text format argument.
  2. Formatted the stats into a local character buffer before drawing, moved timing storage to file scope, removed an unused match-end variable, and reset timing storage in both race-start and session-reset paths. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: hit count and host-authoritative time-alive stats are implemented on the adaptive result cards. Runtime verification through `classic_pair.bat` is still required.

## New request (verbatim, owner order 2026-12-20)

1. "scale it to screen, it's an end screen, make it big"

## Bug 34: Battle result screen should fill the viewport

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: the adaptive Battle result screen is large enough to serve as an end screen and scales with the available screen size.
- Actual: the current portrait grid has small fixed card dimensions and a compact panel.
- Minimal code area: `DrawBattleBoard` viewport/card sizing in `src/port/ui/NetOverlay.cpp`.
- Cause: `blockW`/`blockH` are derived from fixed `cardW`, `faceSize`, and row height, so the result screen remains compact even on a large viewport.
- Attempts:
  1. Sized the result panel to most of the available viewport and derived card width/height from the actual columns and rows. Kept the adaptive four-column grid, existing happy/sad faces, and hit/time-alive stats, with minimum readable dimensions. Review found the portrait could exceed its card; constrained it to card width and reserved space for name/stats below the portrait. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: viewport-scaled Battle result screen is implemented. Runtime verification through `classic_pair.bat` is still required.

## New requests (verbatim, owner order 2026-12-20)

1. "the score screen is now persistent i cannot click it away. it looks bad and should be a little smaller. also balloons remaining should go in there"
2. "i don't like that i goes back to main menu at all. people click around. maybe just freeze/pause the game for everyone and let the host start a new game. the host should jump into the multiplayer menu after a game ended."

## Bug 35: result screen dismissibility, size, and remaining balloons

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: the result screen is dismissible, less dominant than the current full-viewport version, and shows balloons remaining for each participant.
- Actual: the current result board can remain on screen and the latest sizing made it larger without a clear dismissal path; remaining balloons are not shown on its cards.
- Minimal code area: `DrawBattleBoard`, `BattleResultRows`, result payload/session stats, and result-card layout.
- Design: bump the wire protocol to v31 for host-authoritative remaining balloons, add a visible Close button with click dismissal, cap the panel to a moderate maximum size, and display `balloons remaining` alongside hits and time alive.
- Attempts:
  1. Added `balloonsRemaining` to `BattleOverPayload` and session result state, populated it in `TickBattle`, added a Close button/click path, reduced the maximum panel size, and rendered remaining balloons on each card. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  2. Review found the first calculation displayed one balloon for eliminated karts and the size cap still grew with the window. Changed remaining balloons to `0..3`, displayed the value directly, and capped the panel at 1100x650 pixels independent of window scale. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: dismissible, moderately sized result screen with remaining balloons is implemented. Runtime verification through `classic_pair.bat` is still required.

## Bug 36: stay in the frozen Battle scene and let the host start again

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 2, verbatim above.
- Expected: after a game ends, freeze/pause the game for everyone instead of returning everyone to the main menu; the host should go to the multiplayer menu and be able to start a new game.
- Actual: the current exit seam returns the session to `Lobby` and triggers `MAIN_MENU_FROM_QUIT`, so players leave the Battle scene and can click around.
- Minimal code area: `NetSession::ConsumeBattleExitToLobby`, `NetBattleShouldExitToLobby`, the race exit seam in `src/racing/race_logic.c`, and host multiplayer menu/start flow.
- Attempts:
  1. Added `SessionState::BattleResultHold`, a hold entry/exit path, a C bridge, and a frozen render branch. Added host-only multiplayer-menu opening and allowed `StartBattle`/`ArmRaceHost` from the hold state. The first build failed with C2065 because `sBattleResultMenuOpened` was declared after its first use; moved the declaration before `OpenMultiplayerMenu` and placed the C++ GUI include outside the C include block. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  2. Lifecycle review found `RaceSceneLive()` excluded the hold state, causing `NetPuppet::Tick` to reset the ended scene. Included `BattleResultHold` in `RaceSceneLive`, made the tick hold without pacing, and allowed the host's multiplayer menu to open in both hold and lobby states so `StartBattle` can restart. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: frozen Battle result hold, host-only multiplayer-menu opening, and restart path are implemented. Runtime verification through `classic_pair.bat` is still required.

## New request (verbatim, owner order 2026-12-20)

1. "for the close button, you also need to offer a button on the controller, most players play it with a controller, it needs to correspond their controller mapping."
2. "start + b is sufficient. the cryptic input of the controller is useless"

## Bug 37: result screen Close should support the mapped controller button

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: the result screen offers a Close action through the player's existing controller mapping, in addition to the mouse Close button. The owner's follow-up makes the intended shortcut a simple Start + B combination and rejects the cryptic mapped-button hint.
- Actual: the current implementation accepts Start or B independently and displays mapped button names such as physical device labels, which the owner finds cryptic.
- Minimal code area: `DrawBattleBoard` input handling in `src/port/ui/NetOverlay.cpp` and the existing controller/button mapping helpers.
- Attempts:
  1. Read the existing mapped `OSContPad` button state from the player-one controller and added Close dismissal for mapped Start or B. The Close button now displays the registered Start and B names from the input mapping, reusing the existing controller configuration instead of adding a new binding. The first build failed with C2065 because `dismissPos` and `dismissSize` were used before declaration; moved the controller/mouse close check after their geometry declarations. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  2. Review found the first controller path tested held `OSContPad.button` state, which could dismiss the result screen from a button held during gameplay. Switched dismissal to the engine's mapped `buttonPressed` edge and retained the registered Start/B names for the hint. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  3. Follow-up: replaced the independent Start/B actions with a Start + B combination and replaced the mapped-name hint with the plain text `Close (Start + B)`. The shortcut requires both buttons held and at least one new mapped press. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`). Removed the now-unused controller-deck lookup after simplifying the label.
- Fix: Start + B controller shortcut is implemented with the plain Close label. Runtime verification through `classic_pair.bat` is still required.

## Stats implementation order

1. Trace the existing hit counters, elimination order, race clock, and result payload before choosing the smallest data path.
2. Add hit count and host-authoritative time-alive data without changing the adaptive portrait layout unnecessarily.
3. Render the stats on each result card, run `build_check.bat`, update this plan, and verify through `classic_pair.bat` when possible.

## Investigation order

1. Verify the current source and diff for the result board and remaining-player menu.
2. Trace the BattleOver -> result-board -> lobby/main-menu activation path and identify any gate that prevents the board from appearing.
3. Check whether the stock N64 Battle ranking menu and portrait assets are present and distinguish their presence from netplay activation.
4. Run only the smallest relevant check/build after understanding the cause, update this plan, and report the result honestly.

## Next step

None for this report. Runtime evidence confirms the custom result board opens; a visible ranks-5–8 menu requires a Battle with more than 4 result participants. The stock N64 Battle ranking menu remains offline/stock-only and is not activated for netplay.

---


## Source: plans/bugfix-minimap-ghosts.md (merged)

# Bugfix: Other players' ghosts visible on the minimap

## Complaints (verbatim, owner order 2026-12-20)

1. "remove the ghosts from the minimap for other players"

## Bug 38: detonated player ghosts are drawn on the minimap

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: other players' ghost/detonated karts are not drawn on the minimap, while the local player's own presentation remains unchanged unless the code shows that the same filtering is required.
- Actual: `func_8004F3E4` in `src/render_objects.c` draws Battle minimap markers for existing karts. Its Battle branch skips inactive rows and active ghost bombs, but does not skip the separate post-detonation roaming-ghost state, so those ghosts remain eligible for minimap rendering.
- Minimal code area: minimap player/dot rendering and the existing player/ghost state used by Battle netplay.
- Cause: the Battle minimap loop filters only `PLAYER_EXISTS` and `PLAYER_UNKNOWN_0x40`; it does not filter the detonated-ghost flags used by the netplay puppet state.
- Attempts:
  1. Located `func_8004F3E4` and its Battle branch in `src/render_objects.c:2719`. The branch skips inactive karts and `PLAYER_UNKNOWN_0x40` active bombs, but allows post-detonation ghosts through.
  2. Added a Battle-only guard to `src/render_objects.c` that skips other netplay players' post-detonation ghost markers using `PLAYER_INVISIBLE_OR_BOMB`, no active-bomb flag, and negative balloon count. The local player's marker and active-kart markers remain. Build result pending.
- Fix: other netplay players' post-detonation ghost markers are skipped in the Battle minimap loop. Active karts and the local player's own marker remain. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Next step

Runtime verification through `netplay/classic_pair.bat` is still required. The new source and plan changes are uncommitted for owner review.

---


## Source: plans/bugfix-cpu-winner-name.md (merged)

# Bugfix: CPU winner shown as character only

## Complaints (verbatim, owner order 2026-12-20)

1. "if all human players die it says "Mario WINS" (which is probaly the last human player, but it doesn't say the name) instead it should say "CPU (Toad) WINS" or whatever the character is"

## Bug 39: CPU-only winner name lacks CPU identity

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: when every human player is eliminated and a CPU winner remains, the winner banner identifies the CPU and character, such as `CPU (Toad) WINS`, rather than only `Mario WINS`.
- Actual: the reported banner uses the character name without the CPU identity, and may also reflect an incorrect winner slot.
- Minimal code area: Battle winner selection and winner-banner name selection.
- Cause: `DrawBattleWinBanner` handles a human winner through `net.Slot(winnerSlot).name`, but for an unclaimed CPU slot it reads `net.Slot(winnerSlot).character`. That slot is unused and retains its default character (`Mario`). The actual CPU character is already captured per lobby slot through `BattleResultCharacter` for the result screen. The earlier `plans/bugfixes.md` Bug 16 records the same CPU-filler fallback evidence.
- Attempts:
  1. Traced `NetPuppet::TickBattle` and `DrawBattleWinBanner`: the host selects a living CPU correctly; the banner then falls back to the unused roster slot's default `character` instead of the captured result character. Reused the existing `BattleResultCharacter` lookup and will format unused winners as `CPU (<character>)` while preserving human names. Build result pending.
- Fix: `DrawBattleWinBanner` now uses `BattleResultCharacter` for unclaimed CPU slots and formats them as `CPU (<character>) WINS`. Human winner names remain unchanged. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Next step

Runtime verification through `netplay/classic_pair.bat` is still required. The new source and plan changes are uncommitted for owner review.

---


## Source: plans/bugfix-bomb-ghost-transition.md (merged)

# Bugfix: Bomb turns into a ghost when a kart drives into it

## Complaints (verbatim, owner order 2026-12-20)

1. "if somebody drives into a bomb, the bomb will also dissappear (turn into a ghost)"
2. "what did you do? the point of the bomb is, to have one shot to remove a balloon from another player. if i as an alive player drive into the bomb from behind, we both detonate, i loose a balloon and the bomb dies (turns into a ghost)"

## Owner clarification (2026-12-20)

The intended behavior is a mutual detonation: the alive player loses one balloon, and the bomb also completes its ghost transition. My previous edit incorrectly suppressed that detonation and must be reverted.

## Bug 40: kart collision incorrectly detonates another player's bomb

- Status: reverted incorrect edit; intended behavior restored, build green
- Complaint: new request item 1, verbatim above.
- Expected: when a kart drives into another player's active bomb, only the intended collision/damage behavior occurs; the other player's bomb must not independently disappear and turn into a ghost.
- Actual: the bomb is reported to disappear and become a ghost after a kart drives into it.
- Minimal code area: netplay BombKart collision handling and the existing bomb-to-ghost transition, once the shared collision path is identified.
- Cause: `func_802903D8` bomb-vs-live branches call `func_8008FC1C` on the bomb operand whenever that machine owns the bomb. That starts `NetBattleGhostReset` and the bomb-to-ghost transition on every contact, independently of the live kart's balloon loss. The owner now explicitly wants the active bomb to remain after a kart drives into it.
- Attempts:
  1. Located `func_8008FC1C` calls in `src/racing/race_logic.c`: bomb+bomb contacts detonate each owned bomb; bomb+live contacts also call `func_8008FC1C` on the bomb operand when `oneLocal`/`twoLocal` is true. `func_8008FC1C` in `src/effects.c` starts `NetBattleGhostReset` for netplay. This confirmed the reported bomb disappearing on contact.
  2. Narrowed only the bomb-vs-live branches: removed their `func_8008FC1C` detonation calls while preserving the live kart's `VERTICAL_TUMBLE_TRIGGER`, hit reporting, sound, and ownership rules. Left the separate bomb+bomb branch unchanged. Updated the branch comments from `tumble+reset` to `tumble`. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  3. Review found attempt 2 also removed the bomb's existing tumble reaction. Restored `playerOne->triggers |= VERTICAL_TUMBLE_TRIGGER` when the bomb operand is local and the equivalent `playerTwo` case, while leaving `func_8008FC1C` removed only from the bomb+live branches. Updated the remaining hit-reporting comment. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: reverted the incorrect bomb+live suppression with `git checkout -- src/racing/race_logic.c`. The original behavior is restored: the alive kart receives `VERTICAL_TUMBLE_TRIGGER` and loses a balloon, while `func_8008FC1C` detonates the bomb and starts its ghost transition. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`). No BombKart source change remains in this bug's working diff.

## Next step

Confirm through `netplay/classic_pair.bat` that the alive player loses a balloon and the bomb turns into a ghost. The bug plan itself remains uncommitted for owner review.

---


## Source: plans/bugfix-mixed-gp-feedback.md (merged)

# Bugfix and follow-up: mixed Grand Prix feedback (2026-12-20)

## Work items

1. **Alphabetical map list with Battle tags** — feature request
   - **Complaint:** "sort the map list alphabetically but put a [battle] tag to the battle maps"
   - **Expected:** Map list sorted alphabetically, with `[battle]` shown on Battle maps.
   - **Actual:** Map list uses insertion order and does not show Battle tags.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** sort the selected Grand Prix map list alphabetically and tag Battle maps in both the picker and selected list, as requested.

2. **Battle timer only under one minute** — feature request
   - **Complaint:** "in battle maps, only show the timer of one minute is left"
   - **Expected:** Battle countdown is hidden until one minute or less remains.
   - **Actual:** Battle countdown is shown whenever the timer is active.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** show the Battle countdown only when the remaining time is 60000 ms or less.

3. **Per-track score screens and winner presentation** — feature request
   - **Complaint:** "i like a score screen after every track,  bring back the \"player wins\" and the nice graphics for battle mode aswell as for the other races. show the points also in the score screen tiles. but just for like 10 seconds and start the next match."
   - **Expected:** Every track ends with a score screen containing winner presentation and points; the next match starts after about 10 seconds.
   - **Actual:** The GP intermission is a short 6-second hold without the requested per-track score screen and points presentation.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** show portrait result tiles and points after every track, including Battle, and advance after 10 seconds. Reuse the existing winner banner and portrait renderer for both modes.
   - **Follow-up correction:** the first implementation reused the Battle result timestamp, which is zero for normal races and host Battle entries. The score screen now uses a session-owned result timestamp set when points are awarded, so it advances after 10 seconds on host and clients. A previous standalone Battle dismissal cannot suppress a new GP result.

4. **Versus hit feed** — feature request
   - **Complaint:** "streamline the hit feed from battle also to normal races (versus)"
   - **Expected:** The existing hit feed works in normal Versus races as well as Battle.
   - **Actual:** Hit feed reporting is restricted to Battle.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** reuse the hit-feed event for normal races, including puppet collisions. Battle counters, triggers, and balloon behavior remain Battle-only; Star/Boo immunity is checked on emit and receive. Rename the host control to Show hit feed.

5. **Own red shell hits self after a round** — bug
   - **Complaint:** "i was first and my own red shells hit me after a round i think"
   - **Clarifications:** "It happened during the same race, and it was a shell I fired." / "My kart actually spun out from my own shell."
   - **Expected:** A red shell fired by the player cannot spin out that same player during the same race.
   - **Actual:** The reporter was first and their own red shell caused a real spinout in the same race.
   - **Status:** fixed, untested in-game; build passed
   - **Attempts:**
      1. Inspected red-shell collision reporting and shared hit-feed path > owner is read from the actor, while self-hits are explicitly allowed; no fix applied yet. Cause and round-transition behavior still being investigated.
      2. Traced shell updates and item creation > shell updates use `shell->playerId`, but red/green/blue collision code uses `actor->rot[2]` as owner. Found that item creation sets `shell->playerId` but does not visibly set `actor->rot[2]`; checking structure layout and existing ownership documentation before attempting a fix.
      3. Confirmed the structure layouts and existing helper > `ShellActor::playerId` is at offset `0x14`; `OwnerPid()` already returns that field for shells and handles other item types. The vanilla collision path uses `actor->rot[2]`, which is the same offset and therefore the same owner field. This does not explain the self-hit; no ownership edit made.
      4. Checked red-shell targeting > after its delay, a non-Battle shell chooses behavior from `player->currentRank` and `gPlayerPositionLUT`. A stale rank/LUT across a GP hot-swap could target the owner itself. Checking race-start rank initialization next.
      5. Checked the throw flag > `0x1000` is also cleared by banana and fake-box state transitions. Clearing it when a shell launches is intentional item behavior, so changing that flag would be an unsafe fix. No code changed.
      6. Checked race-start state > `init_players()` initializes rank arrays but does not directly initialize `gPlayers[i].currentRank` or `gPlayerPositionLUT`. Red-shell targeting reads both after its delay. `OnRaceStart` also does not reset those two values. Checking the hot-swap/load path and rank update timing before choosing a fix.
      7. Reviewed the shell update and GP transition > red shells can choose `TRIPLE_GREEN_SHELL`, `GREEN_SHELL_HIT_A_RACER`, or `RED_SHELL_LOCK_ON` from `currentRank` and `gPlayerPositionLUT`, and can retain a target across a hot-swap. No single cause is confirmed; stopping here to avoid a speculative third fix attempt.
      8. Owner clarified: the shell hit happened during the same race, and it was the shell the reporter fired. The GP hot-swap theory is ruled out; next investigate same-race launch, target selection, and collision ownership.
      9. Owner confirmed a real spinout, not just a feed message > the bug is in gameplay collision, not only presentation. Next inspect the owner-collision guard for non-Battle races without changing Battle self-hit semantics.
      10. Rechecked the collision guard > the self-hit is accepted only when `temp_lo == actor owner id` AND `actor->flags & 0x1000` is set; collision then breaks early. The shell clears that flag after its throw delay, which means the owner guard is intentionally disabled once the shell is free. The next question is whether non-Battle shells should never self-hit even after that flag clears.
      11. Applied the non-Battle owner guard in `evaluate_collision_between_player_actor` > red-shell collisions now reject the owner before applying the high-tumble trigger in Versus/GP; Battle self-hit behavior is unchanged. Build and in-game verification pending.

## Next step

Items 1–5 are implemented. [`build_check.bat`](build_check.bat) passes after the latest edits. The red-shell owner guard, score-screen timer, and Versus feed still need in-game verification. Changed files are listed in the completion summary. Do not commit.

## Additional requests (2026-12-20)

1. **Close button on end score screen** — feature request
   - **Complaint:** "the end score screen should have a close button and not hold a button (either mouse or gamepad button) - we did that before in battle score screen."
   - **Expected:** End score screen has a close button and no hold-to-dismiss requirement for mouse or gamepad input.
   - **Actual:** Current GP result-screen dismissal uses hold/close behavior that does not match the previous Battle flow.
   - **Status:** implemented for per-track and finale screens, untested in-game; build passed
   - **Decision:** removed hold-to-dismiss from the Grand Prix finale and added a direct Close button plus the existing Start+B shortcut.
   - **Attempts:**
      1. Restored the GP intermission Close button and made dismissal respect `sDismissed`; removed the per-frame reset that made the close action ineffective > build passed. In-game verification is still pending.

2. **More result information** — feature request
   - **Complaint:** "add more information in the battle end screen, like how many hits you did, how many balloons you had left. in the normal races, show total and lap times."
   - **Expected:** Battle results show hits and remaining balloons; normal-race results show total and lap times.
   - **Actual:** Current result tiles do not provide the requested complete information.
   - **Status:** implemented for host and client result data, untested in-game; build passed
   - **Findings:** standalone Battle rows already read hits/balloons from NetSession. GP intermission rows currently take the GP branch and leave those fields at defaults, so GP Battle tiles show zero hits and -1 balloons. `ResultPayload` currently contains only `charOrder` and `gpRaceIndex`, so GP Battle statistics and per-character timing data are not available to clients. Normal-race tiles must not read `playerHUD` directly for remote/puppet karts; host-authoritative result data is required.
   - **Decision:** carry host-produced per-character total/lap times and per-slot Battle statistics in the existing GP Result payload, archive them per race in NetSession, and render those archived values. Bump the protocol version and extend the existing payload round-trip self-check.

3. **Experimental CC tag** — feature request
   - **Complaint:** "in the multiplayer menu, tag everything above 150cc as [experimental]"
   - **Expected:** Multiplayer menu tags settings above 150cc with `[experimental]`.
   - **Actual:** No experimental tag exists for CC values above 150.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** CC labels above 150 now append `[experimental]` in both host and guest labels.

4. **Red shell survives collisions** — bug
   ### Red shell survives collisions (2026-12-20): blocked
   - **Complaint:** "the thing with the red shell is another bug, it seems like if the red shell hits anything, like another green shell, it keeps going. it usually doesn't survive that long. revert the immunity of the shooter of the red shell, but make sure the red shell can break by obstacles."
   - **Expected:** Red shells break on impacts, including other green shells/obstacles, while the shooter's immunity behavior is restored as requested.
   - **Actual:** Red shells can continue after collisions; the previous non-Battle shooter-immunity guard was added in [`actors.c`](src/racing/actors.c), and collision destruction needs review.
   - **Cause:** unknown; the item-vs-item and terrain collision paths already call `destroy_destructable_actor` for moving red shells. Network replication may also recreate a replica from a delayed `Use` event, but this has not been confirmed as the reported symptom.
   - **Attempts:**
      1. Removed the non-Battle red-shell owner-immunity guard added in the previous task and restored the original player collision behavior > build passed. Actor-vs-actor destruction already calls `destroy_destructable_actor` for red shells in several states; the reported survival after a green-shell impact is not yet explained.
      2. Checked the current actor-vs-actor and red-shell destruction paths again > no code change made; the last edit was an unnecessary no-op and is not counted as a fix. The next step is to trace the exact actor state/flags and collision call path before editing.
      3. Traced actor-vs-actor collision, red-shell terrain destruction, and remote `Use`/consume replication > no confirmed root cause and no collision code change made. Next requires in-game actor state/flags at impact or a reproducible two-rig test; do not make another speculative destruction edit.

5. **Always-on hit feed** — feature request
   - **Complaint:** "the hit feed, just make it default, there doesn't need to be an option for that, everybody wants it all the time."
   - **Expected:** Hit feed is always on without an option.
   - **Actual:** Hit feed is controlled by `gMultiplayer.BattleHitFeed` and the multiplayer checkbox.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** hit announcements and the Battle hits column are unconditional. The unused toggle API was removed, and legacy protocol bytes remain only for wire compatibility and are ignored.

## Current tasks

### Result details

- [x] Extend GP result data and archive it per race.
- [x] Populate host timing and Battle statistics.
- [x] Render archived values in result tiles.
- [x] Replay finishers before the archived Result so late-join clients archive finish times, and ignore duplicate replayed Results.
- [x] Run build and self-checks; in-game verification remains pending.

### Red-shell collisions — abandoned

The owner could not reproduce the problem and asked to abandon it for now. No further red-shell collision work is planned. The shooter-immunity guard was reverted, and no collision-fix change was confirmed.

### Score-screen readability and controller close

- [x] Increase race-time and Battle-stat text size and place each statistic on its own line using the existing viewport scaling.
- [x] Label and support the direct Close control with mouse and configured Start or B bindings.
- [x] Abandon the red-shell investigation at owner request.
- [x] Use the existing controller mapping to accept **Start OR B** and show the respective physical button names on the close control.
- **Owner clarification:** "to close is START OR B - (show the buttons on the close button of the respective controller for example (B = STRG (keyboard) = X (xbox controller). i sure you can see that config somethwere"
- **Verification:** [`build_check.bat`](build_check.bat) passes with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK` after the mapped Start/B labels and OR-close behavior were added. In-game mapping and readability verification remains pending.

### Always-on hit feed and final verification

- [x] Make announcements and the hits column unconditional; remove the unused toggle API.
- [x] Keep legacy protocol fields for compatibility and ignore their values.
- [x] Run [`build_check.bat`](build_check.bat): `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.

## ~~Handoff — parked at owner request (2026-12-20)~~ Superseded by the latest owner requests

- **Current status:** score-screen layout, result details, experimental CC tags, and the always-on hit feed are implemented and build-verified. In-game verification remains pending.
- **Red shell:** abandoned at owner request; no further work is planned.
- **Git:** changes remain uncommitted for owner review.

---


## Source: plans/bugfix-client-rejoin-character.md (merged)

# Bugfix: Client rejoin character selection and running-lobby choice

## Goal

A client rejoining a session automatically requests its last character, falls back safely if it is taken, and can use the existing character tile picker in the lobby during the running game without forcing a rejoin.

## Bugs

### Client rejoin lacks the new character selection and running-lobby option (2026-12-21): implemented, build passed, in-game verification pending

- **Complaint (verbatim):** "if i rejoin as the client, is still don't have the new character selection. it should automatically select my last character but leave the option to \"choose character\" in the lobby of the running game"
- **Expected:**
  1. Rejoining as client automatically selects the client's last character when available.
  2. If that character is taken, the client gets a safe fallback instead of being blocked.
  3. The client can still open the lobby's "Choose character" tile picker while the game is running.
- **Actual:** The client does not get the expected new character selection or running-lobby choice after rejoining.
- **Status:** fixed, build passed, in-game verification pending
- **Cause:** the running-game rejoin enters the spectator branch, which only shows kart takeover buttons. The character tile picker is limited to lobby/result states, and spectators have no slot for the normal `Select` path.
- **Findings:** [`NetSession::AdmitSpectator()`](src/engine/network/NetSession.cpp:686) sends `spectating=1` with no slot. [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:417) shows takeover buttons. [`NetSession::RequestTakeover()`](src/engine/network/NetSession.cpp:1888) already sends the selected grid row to the host, and [`HandleTakeover()`](src/engine/network/NetSession.cpp:720) performs the host-authoritative handoff.
- **Decision:** reuse the existing character tile grid for takeable CPU karts. Preselect the saved character when it matches an available kart; selecting another tile requests that kart's takeover. Do not send `Select` for a spectator or change the handoff character after the race has started.
- **Attempts:**
  1. Traced normal rejoin and running-game spectator admission > identified the UI branch mismatch; no networking change yet.
  2. Reuse the existing takeover row flow with a character tile picker > initial implementation built, but review found duplicate-character row selection and missing no-kart message.
  3. Kept the first available row per character, restored the spectator no-kart message, and added a Takeover packet round-trip check > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Fix:** shared character tile picker in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:338), running-game takeover mapping in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:488), and takeover `Welcome` guard in [`NetSession.cpp`](src/engine/network/NetSession.cpp:1310).

### Lobby should visibly preselect the last character without forcing a rejoin (2026-12-21): in progress

- **Complaint (verbatim):** "in the lobby, the last character should already be preselected an visible as icon in the list. they can just say start race or choose character like in original lobby"
- **Expected:**
  1. The last character is already selected and visibly shown as an icon in the lobby list.
  2. The lobby keeps the original "start race" and "choose character" controls.
  3. Rejoining does not require another selection step before those controls are usable.
- **Actual:** The current lobby behavior does not make the saved character visibly preselected in the lobby list.
- **Status:** implemented, build passed, in-game verification pending
- **Owner clarification (2026-12-21):** "NO READY BUTTONS PLEASE. THIS IS JUST ABOUT REJOINING THE BATTLE MID RACE."
- **Scope decision:** no ready button and no start-permission changes. Keep the existing host start controls unchanged. This complaint is only about client rejoin into a running Battle.
- **Cause:** the running-game spectator UI hides the saved-character selection behind a popup and does not visibly mark the preselected character in the lobby list.
- **Attempts:**
  1. Re-read the lobby restore, roster, picker, and start flow repeatedly without changing code > loop guard triggered; no implementation attempt for this complaint yet.
  2. Added a visible selected-character preview and takeover-only character tiles > review found an invalid spectator `SetCharacter` call; removed it and restored the no-kart fallback > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Fix:** selected-character preview in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:348) and saved-character preselection/fallback in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:516). No ready or start button was added.

### Mid-race rejoin needs a primary Rejoin race action with optional character selection (2026-12-21): implemented, build passed, in-game verification pending

- **Complaint (verbatim):** "for human sakes, there should be first an option to \"rejoin race\" and character selection should be optional above."
- **Expected:**
  1. The mid-race client lobby presents a clear "Rejoin race" action first.
  2. Character selection is optional and appears above that action.
  3. The client can rejoin with the preselected last character without being forced through character selection.
- **Actual:** The current spectator tiles request a takeover immediately when clicked, and there is no dedicated "Rejoin race" action.
- **Status:** implemented, build passed, in-game verification pending
- **Cause:** spectator tile clicks immediately requested takeover instead of separating preference selection from the explicit rejoin action.
- **Attempts:**
  1. Made the picker return the selected character and moved `RequestTakeover` behind a dedicated "Rejoin race" button > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Fix:** optional character selection in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:338), with the explicit takeover action in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:521).

## Next step

Verify in a two-instance running Battle that the saved character is preselected, "Choose character" changes only the preference, and "Rejoin race" performs the host-authoritative takeover. Changes remain uncommitted for owner review.

---


## Source: plans/bugfix-overlay-scaling.md (merged)

# Bugfix: Overlay does not scale to the screen and slider controls are not visible

## Goal

Make the overlay menu fill and scale with the game screen, including 4K, and make slider values and controls visible and usable.

## Bugs

### Overlay remains small and sliders are not visible (2026-12-21): fixed, untested in-game

- **Complaint (verbatim):** "well it doesn't, can you look at that? the whole overlay menu should be as big as the screen, and scaled to the resolution (4k, in this case). i cannot see what the sliders do"
- **Expected:**
  1. The whole overlay menu is as big as the screen and scales to the resolution, including 4K.
  2. Slider controls and their values are visible and usable.
- **Actual:**
  1. The screenshot shows a small centered menu rather than a screen-filling, resolution-scaled overlay.
  2. The user cannot see what the sliders do.
- **Status:** fixed, untested in-game
- **Cause:** the inner menu was capped at 1280x800 and auto-resized beyond the viewport. Multiplayer sliders also relied on labels that were not reliably visible.
- **Findings:** [`Menu.cpp`](src/port/ui/Menu.cpp:556) now fills the actual overlay work rectangle and scales from a 1920x1080 reference. Its section children have fixed viewport-height scroll areas. [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:475) draws explicit labels and values above each multiplayer slider and sets the correct ranges.
- **Attempts:**
  1. Nested multiplayer scrolling > visual layout remained wrong.
  2. Multiplayer-only full-screen branch > depended on sidebar state and did not reliably fill the screen.
  3. Window-name correction and shared label formatting > editor diagnostics; reverted the shared label change.
  4. Full viewport sizing, resolution scaling, fixed-height scroll areas, and explicit multiplayer slider labels > build passed; in-game verification pending.
- **Fix:** [`Menu.cpp`](src/port/ui/Menu.cpp) and [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp).

### Sliders are too wide and labels wrap onto separate lines (2026-12-21): implemented, in-game verification pending

- **Complaint (verbatim):** "this is much better now, since the menu actually cover the whole screen. but another weird problem crept in, the sliders are way to wide. it might be suitable for extra small mobile screen, but not for computer screens. there is always a setting label and on another line there is a wide slider. i think it would be better if UI design if the is a label: setting on the same line, maybe except for the track list. heres a screenshot if you know what i mean."
- **Expected:**
  1. Each setting label and its slider controls are on the same row on computer screens.
  2. Sliders have a sensible desktop width instead of stretching across the whole display.
  3. The track list may keep its separate layout.
- **Actual:** The screenshot shows full-width slider rows with each setting label on a separate line.
- **Status:** fixed, build passed, in-game verification pending
- **Cause:** the full-screen overlay exposed the existing slider layout problem: full-width item sizing and separate labels. The attempted shared inline-label fix did not produce a verified layout and was reverted.
- **Attempts:**
  1. Inspected the slider widget and multiplayer layout > identified full-width item sizing and separate labels.
  2. Added an unused compact helper > removed it because its formatting was invalid and it was never called.
  3. Implemented inline labels for `Near`/`Far` in [`UIWidgets.cpp`](src/port/ui/UIWidgets.cpp), capped their desktop width, and switched multiplayer sliders to `Near` > build passed, but the layout was not verified and the approach was abandoned.
  4. Reverted the failed shared-slider and multiplayer slider-layout edits > retained the full-screen overlay and track previews.
  5. Owner approved a local implementation > added compact inline rows in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp) with fixed label columns, capped slider widths, and values formatted beside each slider.
  6. Review found the helper ignored slider changes and reused one ID > corrected it to return changes, use unique labels, and show values beside each slider.
  7. Final review replaced the absolute line offset with default inline placement after the complete label/value text, preserving unique IDs and capped widths.
- **Fix:** compact inline slider rows local to multiplayer; shared slider widget and track list unchanged.

## Next step

Run [`build_check.bat`](build_check.bat) and verify in-game: each multiplayer setting label and value should share a row with its capped-width slider. The track list and shared slider widget remain unchanged. Changes remain uncommitted for owner review.

~~Run [`build_check.bat`](build_check.bat) and verify in-game: the overlay must fill the screen at 4K, section content must scroll vertically, and CPU opponents, finish-line timer, and battle timer must show labels, values, and usable controls.~~ Replaced by the final verification step above.

### UI remains too small despite the full-screen overlay (2026-12-21): implemented, in-game verification pending

- **Complaint (verbatim):** "ok better now, but why not scale everything, higher, so much unused space"
- **Expected:**
  1. Scale the complete overlay UI higher with the screen resolution.
  2. Use the available screen space for readable text, spacing, and controls instead of leaving unused space.
- **Actual:** The screenshot shows the overlay filling the screen, but the UI text and controls remain small relative to the available space.
- **Status:** fixed, build passed, in-game verification pending
- **Cause:** [`Menu.cpp`](src/port/ui/Menu.cpp:534) computed a resolution scale and assigned only `ImGuiIO::FontGlobalScale`. Fixed button/slider padding and other style dimensions were not scaled, so the full-screen container left the UI small.
- **Attempts:**
  1. Traced font initialization and menu style handling > found font-only scaling and fixed style dimensions.
  2. Added a saved base ImGui style and applied `ScaleAllSizes` with a 1280x720 design reference > build passed, but early returns could leave the scaled style active.
  3. Restored the base style before drawing and on early returns, and restored it after each frame > build passed. The scale no longer accumulates.
  4. Reworked widget helpers to preserve their original design values multiplied by the UI scale > review found double scaling after `ScaleAllSizes`.
  5. Changed widget helpers to reuse the active scaled style and removed the menu's second padding multiplication > final build passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Fix:** scale fonts and ImGui style dimensions together in [`Menu.cpp`](src/port/ui/Menu.cpp) and [`UIWidgets.cpp`](src/port/ui/UIWidgets.cpp), with the prior style restored afterward.

