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
- Changed files: `src/port/ui/NetOverlay.cpp`, `src/engine/network/NetProtocol.h`, `src/engine/network/NetPuppet.cpp`, `src/engine/network/NetSession.cpp`, `src/engine/network/NetSession.h`, `tests/net_selfcheck.cpp`, `plans/bugfix-net-battle.md`. No commit.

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
