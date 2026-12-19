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

- Status: blocked / ABORTED on owner order 2026-12-19 23:11 (no code change made)
- Asked: "how could we activate this? i'm sure it is in the code." - the original N64 ingame Battle score screen: all players listed by rank (died first .. survivor), first place happy, others sad, each with the kart portrait.
- Found so far: vanilla Battle finish is `func_8028E438` (race_logic.c) -> `func_80092604()` adds `MENU_ITEM_TYPE_0B0` ("BATTLE RANKING", menu_items.c `func_800A638C` / `func_800ACC50`), which adds per-player portrait items `MENU_ITEM_TYPE_0B1+i` and reads `gBattleResultCursorSelection`. In netplay my Bug 15 fix suppressed it (`NetplaySessionActive()`), so it must be re-enabled/adapted for the net result stage.
- Next: inspect the 0B0/0B1+ item code paths + gPlayerCount/gBattleResultCursorSelection to see what blocks it in net Battle.

## Execution order (round 6) - ABORTED by owner 2026-12-19 23:11

1. Bug 16 -> ABORTED before any edit (status blocked; see findings above).
2. R1 -> ABORTED before investigation completed (status blocked).

## Abort summary (round 6)
- No source file was modified this round; only this MD was written (intake + findings).
- Verified state at abort: round 5 fixes (Bugs 14, 15) were built green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`) and are uncommitted in working tree: `NetProtocol.h`, `NetSession.h`, `NetSession.cpp`, `race_logic.c`, `NetOverlay.cpp`, `net_selfcheck.cpp`.
- Root cause found for Bug 16 without code search: test `mask=03 cpus=1`, winnerSlot=2 = unclaimed CPU filler row -> banner fallback to character name ("Mario WINS"). Human winners already print `net.Slot(slot).name`.
- R1 known so far: vanilla Battle results screen = `func_80092604()` -> `MENU_ITEM_TYPE_0B0` "BATTLE RANKING" + `0B1+i` portraits (`menu_items.c`), which was suppressed in net Battle by the Bug 15 fix (`race_logic.c` `if (!NetplaySessionActive())`). Re-enabling that path (or drawing an equivalent overlay board using `gBattleResultCursorSelection` order) is the route.
- Next step: owner decision on Bug 16 wording for CPU-filler winners and whether to re-enable the vanilla 0B0 ranking screen in netplay.
