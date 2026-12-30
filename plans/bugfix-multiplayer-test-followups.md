# Bugfix: multiplayer test follow-ups

## Release 1.0.4 (2026-12-30): build validated
- **Owner request (verbatim):** "ok i'm done for now. commit all the changes with good summary title and push it as version 1.0.4"
- **Release scope:** review and commit the reviewed multiplayer fixes, item-rule work, tests, and this plan; bump [`CMakeLists.txt`](CMakeLists.txt:6) to `1.0.4`; push `main` to the `fork` remote only and create/push tag `1.0.4`. Do not push to `origin`.
- **Exclusions:** generated/local artifacts (`0'`, `controllerPak_header.sav`, logs, configs, executables) are not release source and will remain untracked or ignored.
- **Verification:** final build and self-checks must pass before commit; visual verification was requested by the owner as complete for the current overlay work.
- **Release contents:** protocol v41 owner-reported lap timing, consolidated race/Battle ranking rows with total GP points, host item-rule persistence and filtering/cooldown behavior, related fixes and self-checks. The incomplete Luigi2/variant work remains excluded.
- **Version update:** [`CMakeLists.txt`](CMakeLists.txt:6) is now `1.0.4`.
- **Validation:** final [`build_check.bat`](build_check.bat:1) completed the Windows Release build, and [`logs/build_check.log`](logs/build_check.log) records `ALL NET SELF-CHECKS PASSED`, `item table filtering ok`, and `tcp transport hostname and numeric IPv4 ok`. The build processes have exited.

## Battle-mode points remain in a separate box (2026-12-30): implemented, visual check pending
- **Implementation:** added a points column to each [`BattleRow`](src/port/ui/NetOverlay.cpp:895), using [`NetSession::GpPointsByChar()`](src/engine/network/NetSession.h:181), and removed the separate [`DrawChampionshipRows()`](src/port/ui/NetOverlay.cpp:1202) call from the Battle box. Removed the main ranking’s unused championship sizing as well. Build and visual verification pending.
- **Owner request (verbatim):** "it's good, but in battle mode the points are still in a separate box"
- **Expected vs actual:** Expected: Battle-mode points are included in the single consolidated ranking rather than a separate box. **Actual:** Battle mode still renders a separate championship/points box.
- **Key findings:** [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:929) computes `showChampionship` from `net.GpActive()` and calls [`DrawChampionshipRows()`](src/port/ui/NetOverlay.cpp:1202), creating a separate points block. Each [`BattleRow`](src/port/ui/NetOverlay.cpp:895) already carries `row.character`, so [`NetSession::GpPointsByChar()`](src/engine/network/NetSession.h:181) can display that kart’s total directly in a new Battle row column. The main ranking also retains unused championship sizing after its separate block was removed.
- **Attempts:**
  1. Intake recorded verbatim before code investigation.
  2. Traced the Battle live box and its championship rendering call.
  3. Add a points column to each Battle row, remove the separate championship block and stale championship sizing, then build and visually verify. No source edit before this finding was recorded.
- **Fix:** include each Battle kart’s total points in its existing row and remove the separate championship display.

## Ranking points show race/total pairs (2026-12-30): implemented, visual check pending
- **Complaint (verbatim):** "u don't understand why points are like 9/9 or 6/6. just 9 or 6 would suffice"
- **Expected vs actual:** Expected: each ranking row shows only the kart’s points value. **Actual:** the points column combines race points and total GP points as `race/total`, producing values such as `9/9` and `6/6`.
- **Cause:** the consolidated row prints `GpPointsForPlace()` and `GpPointsByChar()` together. The latter is the kart’s championship total, matching the earlier points-per-kart display; the former is only the current race’s finish-place value.
- **Attempts:**
  1. Intake recorded verbatim before code investigation.
  2. Traced the consolidated points column and [`NetSession::GpPointsByChar()`](src/engine/network/NetSession.h:181). Also found remaining overlay code still gated by `GpRevealPoints`, despite the menu checkbox being removed.
- **Implementation:** each consolidated ranking row now shows only [`NetSession::GpPointsByChar()`](src/engine/network/NetSession.h:181) as `N pts`. The battle board’s remaining `GpRevealPoints` gate was also removed so GP points remain visible by default without the menu toggle. Build and runtime verification pending.

## Ranking number shows the previous lap’s leader (2026-12-30): implemented, visual check pending
- **Complaint (verbatim):** "the number in the ranking should display who is currently number one and not what he was in the last lap."
- **Expected vs actual:** Expected: the rank number identifies the current race leader. **Actual:** it reflects the order from the previous lap rather than the current leader.
- **Key findings:** [`CollectRows()`](src/port/ui/NetOverlay.cpp:1369) assigns `row.rank` from `pl.currentRank`; [`NetPuppet::SyncRanks()`](src/engine/network/NetPuppet.cpp:2029) writes the host progress rank and then pins finishers. [`NetPuppet::ComputeProgressRanks()`](src/engine/network/NetPuppet.cpp:1649) derives rank from current lap plus lap fraction. The consolidated overlay then re-sorted rows by completed-lap timestamp, while the badge still printed the stored live rank. That mixed two different orderings in one list.
- **Attempts:**
  1. Intake recorded verbatim before code investigation.
  2. Traced [`CollectRows()`](src/port/ui/NetOverlay.cpp:1369), [`NetPuppet::SyncRanks()`](src/engine/network/NetPuppet.cpp:2029), the consolidated timestamp sort, and the badge’s use of `row.rank`.
  3. Traced [`OnRaceStart()`](src/engine/network/NetPuppet.cpp:2176) rank-provider setup and [`NetPuppet::ComputeProgressRanks()`](src/engine/network/NetPuppet.cpp:1649).
  4. Reviewed existing [`RankDiag`](logs/Spaghetti%20Kart.log:344) output; host engine ranks and stamps agree in the sampled logs. Confirmed the new timestamp re-sort is the conflicting ordering introduced by the consolidation.
- **Decision:** keep the single consolidated list in the authoritative current-race rank order. Display lap totals, relative gaps, race points, and total GP points on those rows, but do not re-sort by previous-lap completion timestamps. Remove the now-unused custom foldable-header helper with the deleted sections.
- **Implementation:** removed the completed-lap timestamp re-sort from the consolidated ranking and deleted the unused [`ScaledFoldableHeader()`](src/port/ui/NetOverlay.cpp:162) helper. The list keeps the authoritative current-race order, so its first row and rank badge identify the current leader. Build and runtime verification pending.

## Owner confirmations (2026-12-30): runtime confirmed
1. **Roulette appearance (verbatim):** "that they appear in roulette is ok."
   - The owner accepts banned items appearing during the roulette animation.
2. **Item disappearance (verbatim):** "i cannot reproduce item disappearing anymore right now."
   - The owner currently cannot reproduce the item-disappearance symptom. The investigation remains open for retesting if it returns; this is not a permanent-fix confirmation.
3. **Banned rewards (verbatim):** "i can confirm that the items do not get rewarded that are banned."
   - The owner confirms that banned items are not rewarded.

Only the older roulette/reward-list entries directly resolved by these confirmations are marked `~~obsolete~~` below. The item-disappearance investigation remains open separately for retesting if the symptom returns.

### Remaining open items
1. Item-rule removal UI click verification.
2. Timer/leader-time semantics.
3. Thunderbolt frequency/denial behavior.
4. CPU-test Thunderbolt denial.
5. Earlier crash/diagnostic follow-ups.

## Single ranking list consolidation (2026-12-30): implemented, visual check pending
- **Follow-up implementation:** added the consolidated row timing and points columns after removing the separate sections. The list now uses live rank order before the first completed lap and completed-lap timestamp order afterward. Build and visual verification pending.
- **Points correction:** replaced [`GpRacePlaceOfChar()`](src/engine/network/NetSession.h:259) in the consolidated rows with a lookup over the current [`GpFinishCount()`](src/engine/network/NetSession.h:239) finishers, so race points update from actual crossings rather than a previous archived race. Build and visual verification pending.
- **Points correction found in final review:** [`GpRacePlaceOfChar()`](src/engine/network/NetSession.h:259) reads the previous archived race, not live race points. Replace the consolidated row calculation with the current [`GpFinishers`](src/engine/network/NetSession.h:606) / [`GpFinishCount()`](src/engine/network/NetSession.h:239) data so race points update as karts cross the line. Build and visual verification pending.
- **Owner request (verbatim):** "this is getting messy. can we have just one ranking list, every player name just once. and rows that show lap times, points. you don't need to toggle, the column, since you can just resize the column to not show these things.
the multiplayer option "reveal GP points" is on by default. and doesn't need to be selectable in the multiplayer menu"
- **Expected vs actual:** Expected: one ranking list with each player shown once, rows containing lap times and points, no separate foldable/column toggles, and GP points revealed by default without a multiplayer-menu checkbox. **Actual:** the overlay has separate ranking, lap-time, and points sections with toggles, and the multiplayer menu exposes a GP-points reveal checkbox.
- **Key findings:** [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1639) draws the live ranking, then a separate lap-time section and [`DrawChampionshipRows()`](src/port/ui/NetOverlay.cpp:1697). [`CollectRows()`](src/port/ui/NetOverlay.cpp:1349) already provides each kart's identity and live rank. [`NetSession::GpPointsByChar()`](src/engine/network/NetSession.h:181) stores championship totals; [`NetSession::GpRacePlaceOfChar()`](src/engine/network/NetSession.h:259) and [`NetSession::GpPointsForPlace()`](src/engine/network/NetSession.h:249) provide current-race place/points. [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:1017) exposes the reveal-points checkbox and [`ShowLapTimes`](src/port/ui/MultiplayerWindow.cpp:673) exposes the lap-time toggle.
- **Implementation:** removed the separate lap-time and points sections and both menu checkboxes. The live ranking now has lap/time/race-and-total-points columns, and points remain revealed during a GP. Build and visual verification pending.

## Foldable label font and first-round lap ordering (2026-12-30): open
- **Owner request (verbatim):** "the labels like "Lap times" "Points per race" are still too small.
in the first round, to not try to order the players by ranking, there are no lap times yet"
- **Expected vs actual:** Expected: clearly readable collapsible-section labels and no ranking-based lap-time display before the first lap is completed. **Actual:** labels remain too small and the lap section tries to order players by ranking before lap times exist.
- **Cause:** [`ScaledFoldableHeader()`](src/port/ui/NetOverlay.cpp:164) changed `FontGlobalScale`, but the running overlay still rendered the labels too small. The lap section also sorts and renders rows before any completed lap exists.
- **Attempts:**
  1. Intake recorded verbatim before code investigation.
  2. Previous `FontGlobalScale` change did not produce readable labels in the running overlay.
  3. Replaced it with [`ScaledFoldableHeader()`](src/port/ui/NetOverlay.cpp:164), which draws clickable labels at `fs * 1.35` using the overlay font. Lap details are now gated by `anyCompletedLap`, so no lap-time ordering or rows appear before the first completed lap. Build and visual verification pending.

## Foldable overlay labels and lap rank badges (2026-12-30): implemented, visual check pending
- **Owner request (verbatim):** "increase the font size of labels of the foldable sections, they are very small.
lap times could also use a ranking number."
- **Expected vs actual:** Expected: larger labels for foldable sections and a ranking number in lap-time rows. **Actual:** labels are very small and lap-time rows have no rank number.
- **Key findings:** [`ImGui::CollapsingHeader()`](src/port/ui/NetOverlay.cpp:1660) uses ImGui's default font, while the ranking rows use the overlay's scaled [`fs`](src/port/ui/NetOverlay.cpp:1512). The lap rows omitted the rank badge that [`CollectRows()`](src/port/ui/NetOverlay.cpp:1349) already supplies through `RankRow::rank`.
- **Implementation:** added [`ScaledFoldableHeader()`](src/port/ui/NetOverlay.cpp:162) to enlarge only the header font scale and reuse the existing rank-badge colors/text in lap-time rows. Build and visual verification pending.

## Lap-time details ordering (2026-12-30): implemented, visual check pending
- **Owner request (verbatim):** "ok, the lap times should be in order, by who is first at end of a lap. now it's moving up and down like in the live ranking."
- **Expected vs actual:** Expected: lap-time details ordered by who finished each lap first, not by live ranking. **Actual:** rows move up and down like the live ranking.
- **Cause:** the lap section iterated the live-rank-sorted `rows` array directly.
- **Attempts:**
  1. Intake recorded verbatim before code investigation.
  2. Added a separate [`lapRows`](src/port/ui/NetOverlay.cpp:1664) list sorted by completed-lap count, completion timestamp, and stable player ID. The live ranking order is unchanged.
- **Fix:** sort lap details by completed-lap timestamp with stable tie-breaking. Build and visual verification pending.

## Overlay lap-time and points sections (2026-12-30): implemented, visual check pending
- **Sync note:** [`build_check.bat`](build_check.bat:1) returned `OK`, but the combined build/sync command was terminated by `SIGKILL` after printing `OK`. Netplay executables are being synced separately before visual verification.
- **Complaint (verbatim, numbered as given):**
  1. it's way too small, i can barely read it.
  2. i can just see the names, not the karts, and now everything is just "CPU". at least add Kart name + player name exactly like in the ranking
  3. i no longer see what lap the player completed.
  4. have the same colors like the other ranking boxes
  5. while we're at it, also make the points per race foldable
- **Expected vs actual:** Expected: readable foldable sections below the rankings, with kart and player identity, completed lap, timing/gap information, and colors matching the ranking boxes; points per race also foldable. **Actual:** the lap section is too small, uses only names/all CPU, omits completed lap, and does not match ranking colors; points per race is not foldable.
- **Key findings:** [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1603) draws the main ranking with scaled columns, [`CharacterColor()`](src/port/ui/NetOverlay.cpp:164), and human/CPU name colors. The new lap section instead used [`ImGui::TextUnformatted()`](src/port/ui/NetOverlay.cpp:1694), printed only `row.name` or `CPU`, and omitted the lap counter. [`DrawChampionshipRows()`](src/port/ui/NetOverlay.cpp:1202) was called directly, so points could not be folded.
- **Attempts:**
  1. Intake recorded verbatim before code investigation.
  2. Compared the lap section with the existing ranking renderer and confirmed the missing kart name, player name, lap count, scale, and color paths.
  3. Replaced plain lap text with scaled kart/player/lap/time columns using the ranking colors, and wrapped [`DrawChampionshipRows()`](src/port/ui/NetOverlay.cpp:1697) in a collapsible “Points per race” header. Build and visual verification pending.

## Overlay lap-time details section (2026-12-30): implemented, visual check pending
- **Owner request (verbatim):** "it can be an own section below the rankings"
- **Scope:** move the live completed-lap totals and relative gaps into a foldable section below the ranking rows in [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1603). Keep the existing per-machine lap-time toggle. Revert the unrelated Grand Prix settings-header change made in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:852).
- **Implementation:** ranking rows again show only the lap counter. The lap-time details use [`ImGui::CollapsingHeader()`](src/port/ui/NetOverlay.cpp:1698) below those rows, with completed-lap totals and same-lap relative gaps. [`build_check.bat`](build_check.bat:1) returned `OK`; visual verification is pending.
- **Subtask 2 follow-up — owner-reported counts:** final diff review found that remote karts were still using the engine display lap count for timing. Added `StatePayload.completedLaps` to protocol v41 so snapshot timing uses the owner’s count on every machine. Also include the foldable lap-details section in the initial overlay height. Build and runtime verification pending.

## Multiplayer menu Grand Prix section (2026-12-30): ~~obsolete~~
- **Reason:** superseded by the owner's clarification that the foldable section belongs below the rankings overlay, not in the multiplayer settings menu.
- **Owner request (verbatim):** "ok i think that is good, but can you make that section foldable somehow?"
- **Scope:** make the existing host Grand Prix section collapsible with the standard ImGui collapsing header, preserving its map list, timers, and Start Grand Prix behavior.
- **Implementation:** changed [`DrawSessionWidgets()`](src/port/ui/MultiplayerWindow.cpp:852) to use [`ImGui::CollapsingHeader()`](src/port/ui/MultiplayerWindow.cpp:852) with `ImGuiTreeNodeFlags_DefaultOpen`; the settings remain inside the section. [`build_check.bat`](build_check.bat:1) returned `OK`; visual collapse/expand verification is pending.

## Timer and relative lap times (2026-12-30): open
- **Subtask 1 — wire format:** added protocol v41 and three display-only cumulative completion timestamps to [`StatePayload`](src/engine/network/NetProtocol.h:593), with round-trip coverage in [`tests/net_selfcheck.cpp`](tests/net_selfcheck.cpp:78). This lets the overlay compare karts at the same completed lap. No ranking or result behavior changes. [`build_check.bat`](build_check.bat:1) returned `OK`; tracker/overlay work is not implemented yet.
- **Subtask 2 attempt 1 — tracker and overlay:** connected owner-side forward crossings, remote snapshot timestamps, and a display-only cumulative total/gap column with a saved toggle. [`build_check.bat`](build_check.bat:1) returned `FAILED` with error C3892 at [`src/port/ui/NetOverlay.cpp`](src/port/ui/NetOverlay.cpp:1670): `completedLaps` was declared `const` but assigned in the new timing block.
- **Subtask 2 attempt 2 — correction:** removed the invalid assignment and overlapping `snprintf`, and changed the gap calculation to compare the leader at the same completed lap. Added [`GpRelativeGapCs()`](src/engine/network/NetProtocol.h:912) and assertions for the 30/36-second and two-lap examples. Build and runtime verification are pending.
- **Subtask 2 attempt 3 — build passed, display hardening:** [`build_check.bat`](build_check.bat:1) returned `OK`. The overlay now uses the engine's current completed-lap count to select timestamps, requires other karts to have completed that same lap before comparison, and formats gaps in seconds. Runtime verification remains pending.
- **Subtask 2 attempt 4 — owner/report and reverse-crossing review:** found that clients also need owner-reported completed-lap counts, and reverse crossings must clear later-lap timestamps. Added owner-reported lap counts and regression clearing in [`NetPuppet`](src/engine/network/NetPuppet.cpp:1112), with crossing-only diagnostics. [`build_check.bat`](build_check.bat:1) returned `OK`; host/client runtime verification is next.
- **Complaint (verbatim):** ".the timer is still bad, it is always counting for everyone. i just need the lap times and show the relative time to the other people.
lap times should be toggable.
if for example one person has 30 seconds per lap and the other has 36 seconds, it just shows +6 on that person. if they do 2 laps, add the seconds, for example if both have the same lap times again, show 60seconds and +12s."
- **Expected vs actual:** Expected: lap times are toggleable, and each other kart shows a relative gap to the leader that accumulates across completed laps (for example, 30 vs 36 seconds gives +6 after one lap and +12 after two). **Actual:** the timer is always counting for everyone and the requested relative lap-time behavior is not present.
- **Key findings:** [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1603) renders `gCourseTimer - gTimePlayerLastTouchedFinishLine[row.pid]`, a running current-lap clock, not completed-lap totals. [`NetPuppet::TickGrandPrix()`](src/engine/network/NetPuppet.cpp:1687) records actual crossing timestamps in `mLapCompletionCs`, but only after the host/GP gate. [`ResultPayload`](src/engine/network/NetProtocol.h:766) is final-only. Actual crossings are detected in [`update_player_path_completion()`](src/code_80005FD0.c:1455); [`func_8028E298()`](src/racing/race_logic.c:144) writes projected timestamps and must not be treated as completed-lap evidence. State packets already map lobby slots to playerIds and are relayed by the host.
- **Cause:** the live overlay uses shared/projected timing state instead of actual completed-lap crossing totals, and clients lack a live completed-lap source.
- **Attempts:**
  1. Intake recorded verbatim before code search, grep, read_file, or build.
  2. Traced the overlay, actual crossing detector, host result tracker, StatePayload serialization/relay, slot mapping, and settings UI. No build or source edit yet.
- **Decision:** use a display-only live completed-lap tracker, add actual crossing timestamps to StatePayload for remote karts, and add a saved per-machine “show lap times” checkbox. Do not alter ranking or final race scoring.
- **Next step:** implement the tracker in [`NetPuppet`](src/engine/network/NetPuppet.h:25), reuse its existing slot mapping, and replace the overlay’s running clock with completed-lap totals plus relative gaps.

## No items awarded after final reward filtering (2026-12-30): fixed by rule adjustment, runtime verified
- **Complaint (verbatim):** "still no items awarded"
- **Expected vs actual:** Expected: banned items are excluded from the final reward selection, while allowed items are still awarded. **Actual:** the in-game test reports that no items are awarded.
- **Cause:** fresh host logs show the local kart at rank 7 (8th place) repeatedly rolling `ITEM_NONE`. The saved rules ban every item in the base table at ranks 6 and 7 (7th and 8th place): IDs 6, 7, 8, 10, 14, and 15. Other karts at other ranks still receive items. The filtered roll is therefore empty for the local kart, not merely failing to display a reward.
- **Attempts:**
  1. Intake recorded verbatim before code search, log reading, or build.
  2. Reviewed fresh host and client logs and the saved rules. Confirmed the local rank-7 roll returns `ITEM_NONE` because all base-table items at that rank are banned; CPU rolls at other ranks return valid item IDs.
  3. Owner said: "i think you are right, this was the reason. i did a new test and removed some bans."
  4. Updated host configuration now includes item ID 7 as a Limit rule and no longer bans every item at rank 7. Fresh host logs show the local rank-7 roll returns item 7 and logs `item awarded pid=0 window=1 item=7 type=7 state=7` repeatedly.
- **Fix:** the owner removed enough Bans to leave allowed items at the back ranks. The final reward selection now awards allowed items while banned items remain excluded. The roulette animation was not changed. [`build_check.bat`](build_check.bat:1) returned `OK` and `git diff --check` passed.

## Final reward filtering scope (2026-12-30): owner selected
- **Owner instruction (verbatim):** "Keep the original roulette unchanged and finish only the final reward filtering, then verify it in-game"
- **Scope:** do not change the roulette animation or its state machine. Verify only the final item-reward selection and award path.
- **Current state:** the roulette is restored to its original animation. The remaining unfiltered compatibility human and CPU reward paths are routed through [`RollItemForPlayer()`](src/engine/RaceManager.cpp:238). Forced item overrides are validated against the same Ban rule before entering the item window. Runtime verification now shows allowed items being awarded after the owner removed the Bans that emptied the back-rank lists.

## Item roulette disappeared after the latest change (2026-12-30): blocked
- **Complaint (verbatim):** "item roulette box is now gone"
- **Expected vs actual:** Expected: the item-box roulette remains visible and shows only eligible items. **Actual:** the roulette disappeared after the new filtered roulette implementation.
- **Cause:** the custom filtered roulette changed the original state machine and the visible box disappeared. The original animation was restored, but the Ban-filtering fix is still not verified.
- **Attempts:**
  1. Recorded the runtime regression before further code changes.
  2. Removed the custom roulette state implementation and restored the original three roulette states in [`func_8007B34C()`](src/update_objects.c:2530), preserving the existing visible animation. The separate eligible-item filtering remains for the final reward selection.
  3. Tried a post-animation texture filter, but it was unused after the animation was restored and was removed. The roulette is now back to the original state machine.
  4. Found that the diagnostic called [`RaceManager_GetEligibleItems()`](src/engine/RaceManager.cpp:309) with a null buffer and expected a count, but that API returned zero in that case. Changed it to return the eligible count without writing.
- **Fix:** the original roulette animation has been restored, but the Ban-filtering work is blocked. Repeated attempts did not produce a verified fix and one attempt caused a visible regression.
- **Disposition (2026-12-30):** ~~obsolete~~ — superseded by the owner’s confirmation that banned items appearing in the roulette is acceptable.

## Banned items still appear in the random item box (2026-12-30): blocked
- **Complaint (verbatim):** "i don't understand, it still doesn't work. keep going until it works. if an item is banned, remove it from the item list. the random item box, do not reward it or even show it in the random item box."
- **Expected vs actual:** Expected: a banned item is absent from the item list and cannot appear in the random item box. **Actual:** the banned item still appears despite the previous filtering changes.
- **Cause:** the final reward roll is filtered, but the roulette still uses hard-coded item textures. The attempted roulette rewrite caused a regression, and repeated attempts have not produced a verified fix.
- **Attempts:**
  1. Intake recorded before code search, log reading, or build.
  2. Reviewed fresh host logs: back-rank rolls return `ITEM_NONE`, but other ranks return IDs such as 3, 4, and 9 even where those items are absent from the registered base table. This means the remaining issue is not just empty rolls; the running build or replicated rule set must be checked before another edit.
  3. Confirmed the executable timestamps match the latest build and the new roll diagnostics are present. Found the actual display bug in [`func_8007B34C()`](src/update_objects.c:2594): states 3–5 previously called [`func_80072E54()`](src/update_objects.c:574) with hard-coded texture ranges, so the roulette showed every item, including banned items and items absent from the current table. The final roll was filtered, but the roulette was not.
  4. Added a shared eligible-item list in [`RandomItemTable::EligibleItems()`](src/engine/RandomItemTable.cpp:99), a C boundary in [`RaceManager_GetEligibleItems()`](src/engine/RaceManager.cpp:300), and a filtered roulette in [`update_item_window_roulette()`](src/update_objects.c:2536). The roulette now uses the same rules as the reward roll and skips directly to the empty-window path when no eligible item exists. The build passes; runtime verification is still required.
  5. Timestamp review found the host and client executables were still the older 04:47 build while the workspace release was newer. Syncing the latest build through [`netplay/common.bat`](netplay/common.bat:19) before runtime verification.
- **Fix:** blocked. The final reward selection has filtering, but the roulette still needs a safe, verified correction. No further unverified edits were made after restoring the original animation.
- **Disposition (2026-12-30):** ~~obsolete~~ — the owner accepts roulette appearance and confirms that banned items are not rewarded.

## Items disappear after pickup — latest retest (2026-12-30): cause confirmed
- **Complaint (verbatim):** "did another test. all the items disappeared. i even got that buzzing sound, from host and client. hell, do something about it."
- **Expected vs actual (1):** Expected: collected items remain available after pickup, without an error sound. **Actual:** items still disappear after pickup on both host and client, and the buzzing sound plays on both machines.
- **Cause:** the saved host rules ban every item available at zero-based ranks 5, 6, and 7 (6th, 7th, and 8th place). [`RollItemForPlayer()`](src/engine/RaceManager.cpp:208) assigns those items zero weight, [`RandomItemTable::RollWithOverrides()`](src/engine/RandomItemTable.cpp:45) finds `totalWeight == 0`, and returns `ITEM_NONE`. [`func_8007AFB0()`](src/update_objects.c:2388) then plays the existing `SOUND_MENU_FILE_NOT_FOUND` buzz. The items are not being awarded and then disappearing; they are never awarded at those ranks.
- **Log evidence:** both machines select `mk:human_grand_prix` and `mk:cpu_grand_prix` with non-null tables, ruling out the earlier table-selection hypothesis. Host logs repeatedly show `item roll pid=0 rank=7 ... rolled=0`; client logs show `item roll pid=0 rank=6 ... rolled=0`. A client roll at rank 4 succeeds with item 5, proving the roll path works when an unruled item is available.
- **Saved-rule evidence:** [`netplay/host/spaghettify.cfg.json`](netplay/host/spaghettify.cfg.json:307) contains eight rules, all with mode `2` (`Ban`), including item IDs 6, 7, 8, 10, 14, and 15. Those are exactly the items available at zero-based ranks 5, 6, and 7 in [`RegisterHumanItemTable()`](src/engine/registry/RegisterItemTables.cpp:80). Triple Green Shell (ID 4) is only in zero-based ranks 0 and 1 of that table, so it cannot appear at ranks 5–7 without a positive custom Limit rule. Rank 4 is not fully banned: red shell (ID 5) and mushroom (ID 12) remain unruled, matching the successful client roll.
- **Attempts:**
  1. Intake recorded before code search, log reading, or build.
  2. Added gated item-use and roll diagnostics; [`build_check.bat`](build_check.bat:1) returned `OK` and `git diff --check` passed.
  3. Reviewed fresh host/client logs and saved rules. Confirmed valid tables, empty rolls caused by all available items being banned, and the resulting error sound.
- **Fix:** no code change is appropriate without changing the intended rules. The owner must choose whether to clear Bans, add a positive Limit rule for Triple Green Shell, or keep the current rules and only suppress the error sound. No settings were changed.

## Banned items must not enter the item reward list (2026-12-30): open
- **Complaint (verbatim):** "so if the item is banned, it should not even be in the item reward list. that random item gamble thingy in top center, shouldn't feature that item at all. it should not award it and then remove it. it should not. there is no \"no item\" reward or a \"banned item\" reward. it simply doesn't exist. fix the whole item box"
- **Expected vs actual:** Expected: banned items are excluded from item-box rewards before selection; there is no `ITEM_NONE` or banned-item reward and no error sound for that case. **Actual:** the current roll path can return `ITEM_NONE` when no allowed item remains, which is presented as an empty reward and triggers the existing error sound.
- **Cause:** under investigation in [`RollItemForPlayer()`](src/engine/RaceManager.cpp:208), [`RandomItemTable::RollWithOverrides()`](src/engine/RandomItemTable.cpp:45), and [`func_8007AFB0()`](src/update_objects.c:2388).
- **Attempts:**
  1. Clarification recorded verbatim before further code investigation.
  2. Traced [`RollItemForPlayer()`](src/engine/RaceManager.cpp:216), [`RandomItemTable::RollWithOverrides()`](src/engine/RandomItemTable.cpp:48), [`func_8007AFB0()`](src/update_objects.c:2405), and item-window state 6 in [`func_8007B34C()`](src/update_objects.c:2534). Confirmed that zero-weight rule overrides are applied before selection, while an empty roll previously reached the error-sound path.
  3. Changed zero-weight overrides to remove items before selection in [`RandomItemTable::RollWithOverrides()`](src/engine/RandomItemTable.cpp:48), with zero-weight exclusion taking precedence over later positive overrides for the same item.
  4. Changed [`func_8007AFB0()`](src/update_objects.c:2405) to stop playing the error sound and changed item-window state 6 in [`func_8007B34C()`](src/update_objects.c:2586) to close without an award when no eligible item exists.
  5. Added [`tests/item_table_selfcheck.cpp`](tests/item_table_selfcheck.cpp) for pre-selection exclusion, override precedence, table immutability, and all-excluded rolls. The focused check now runs against the real implementation and prints `item table filtering ok`; it is wired into [`build_check.bat`](build_check.bat:28).
  6. Final audit found sibling empty-reward paths: cooldown denials returned `ITEM_NONE` after selection, and the Boo fallback could finish with no item or select past its candidate array. Filtering now occurs before selection, empty Boo results return failure, and the candidate RNG uses the inclusive upper bound correctly.
  7. Earlier [`build_check.bat`](build_check.bat:1) runs returned `OK`; `git diff --check` also passed. The focused check passed with `item table filtering ok`.
  8. Final review found that forced grants could bypass the new roll filtering. A forced-grant validation edit was attempted, but the first build failed because [`playerHUD`](src/code_80057C60.h:422) was undeclared in [`RaceManager.cpp`](src/engine/RaceManager.cpp:280). The declaration was added and the build passed, but final review then found [`playerHUD`](src/code_80057C60.c:335) has only four entries while the roll API accepts eight player IDs. That new unconditional HUD access is unsafe and is being removed; forced-grant validation must not index the HUD from the roll API.
  9. Final review confirmed the forced-grant bypass was still present after removing the unsafe HUD access. Added [`RaceManager_ItemRuleAllowsItem()`](src/engine/RaceManager.cpp:262) to validate forced items at the item-window boundary without indexing the four-entry HUD from the roll API. The override is cleared and denied items return `ITEM_NONE`, using the existing empty-window reset.
  10. Final review found the Grand Prix Boo fallback could still return success with `item=0`, an explicit “no item” reward. Changed that branch in [`func_8007B040()`](src/update_objects.c:2425) to return failure without an empty reward or buzz.
  11. Final verification: [`build_check.bat`](build_check.bat:1) returned `OK`, including the focused item-table check; `git diff --check` passed. The focused check also passed independently with `item table filtering ok`.
- **Fix:** pre-selection zero-weight/Ban/cooldown filtering, exclusion of `ITEM_NONE` from rolls and drop percentages, forced-grant validation, no-eligible-item window reset, and Boo empty-result handling are implemented in code. Build and focused checks pass; multiplayer runtime verification remains pending. No commit or push was made.
- **Disposition (2026-12-30):** ~~obsolete~~ — the owner accepts roulette appearance but confirms banned items are not rewarded, superseding the original reward-list complaint.

## Items disappear after pickup (2026-12-30): diagnostics implemented, build checked
- **Owner request (verbatim):** "what are you talking about? add some DEBUGGING LOGGING for the item usage ingame..."
- **Approved diagnostic scope:** add toggleable in-game logs for pickup, item-use input, item use/consumption, item-window timer consumption, and network item events. Reuse the existing debug CVar/log path; no behavior change.
- **Implementation:** added gated logs in [`src/racing/actors_extended.c`](src/racing/actors_extended.c), [`src/update_objects.c`](src/update_objects.c), and [`src/engine/network/NetPuppet.cpp`](src/engine/network/NetPuppet.cpp). They are controlled by the existing `gNetBattleDebug` setting and use the existing `NetBattleLog` path.
- **Events logged:** pickup request, awarded item, controller item-use input, item use and blocked use, item-window consumption, item-window timer consumption, network item events, and network item clears. Logs include player ID, item ID, window/state/flags where relevant, and raw controller button bits for item-use input.
- **Tasks:**
  - [x] Add gated item-usage diagnostics in the current source.
  - [x] Run `build_check.bat`: returned `OK`; `git diff --check` also passed.
  - [ ] Leave the fix investigation blocked until the new log identifies the caller.
- **Verification:** runtime verification pending. Enable **Netplay Battle Debug**, reproduce the pickup/disappearance, and inspect [`netplay/host/logs/Spaghetti Kart.log`](netplay/host/logs/Spaghetti%20Kart.log) for the new events.

## Items disappear after pickup (2026-12-30): blocked, runtime evidence required
- **Complaint (verbatim):** "ok now all items disappear after pickup"
- **Expected vs actual:** Expected: collected items remain available in the item window after pickup. **Actual:** all collected items disappear immediately after pickup.
- **Cause:** unknown
- **Attempts:**
  1. Intake recorded before code investigation.
  2. Read the current pickup/item-window and item-use paths: [`func_8007ABFC()`](src/update_objects.c:2344) queues an override, [`func_8007AFB0()`](src/update_objects.c:2388) assigns the item, [`func_8007B34C()`](src/update_objects.c:2517) mirrors it to `currentItemCopy`, and [`check_player_use_item()`](src/racing/actors_extended.c:1002) consumes it only when `Z_TRIG` is pressed.
  3. Earlier host-log entries showed `item use input ... button=2000` followed by `item consume`, but those entries came from the removed diagnostic build and cannot establish the current runtime behavior.
  4. Traced the native controller read path and the item-window state machine. Fresh pickup has `unk_058 = 0`; the possible consumers are [`player_use_item()`](src/racing/actors_extended.c:943), the window's bit-2 branch, and [`NetPuppet::ClearLocalItem()`](src/engine/network/NetPuppet.cpp:3836).
  5. The newest log tail contains only puppet/rank diagnostics and no item-use lines. No further source change was made because the current caller cannot be established from the available evidence.
- **Fix:** blocked. Need a fresh current-build log or a targeted diagnostic that records the pickup, each consumption caller, `currentItemCopy`, window state/flags, and raw controller button bits. No more blind edits.

## Latest player-test reports (2026-12-30 02:33): intake
- **1. Items disappearing (fixed in code, runtime verification pending):** "the items disappeared, like i told you, i banned most other items and the tripple green shell just vanished after receiving it."
  - **Expected vs actual:** Expected: the Triple Green Shell remains available after pickup. **Actual:** it vanished after receipt. **Cause:** [`update_controller()`](src/main.c:346) and [`freecam_update_controller()`](src/enhancements/freecam/freecam.cpp:400) treated raw bit `4` (`CONT_D`/`BTN_CDOWN`) as `Z_TRIG`, so C-down input could consume an item. **Attempts:** intake and runtime log evidence recorded; the incorrect fallback was removed in both controller update paths. **Fix:** removed the raw-bit fallback while preserving the real `BTN_Z`/`Z_TRIG` mapping. [`build_check.bat`](build_check.bat:1) returned `OK`; runtime verification of D-pad down no longer consuming an item remains pending.
- **2. Item-rule removal (fixed in code, runtime verification pending):** "i still cannot remove the item rules from the multiplayer menu"
  - **Expected vs actual:** Expected: item rules can be removed from the multiplayer host menu. **Actual:** the X button did not respond when clicked. **Cause:** the selectable rule row used the full available width, placing the X button beyond the usable row. **Attempts:**
    1. Intake recorded verbatim before further investigation.
    2. Inspected [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:389): the existing `X##ItemRule` button erases the local vector and calls [`NetSession::SetItemRules()`](src/engine/network/NetSession.cpp:1528); the setter is host-only, saves rules, and sends a lobby snapshot.
    3. Owner clarified (verbatim): "The X button does not respond when clicked." Confirmed the full-width selectable row displaced the small X button.
    4. Changed [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:389) to reserve the delete-button width plus item spacing in each selectable row. [`build_check.bat`](build_check.bat:1) returned `OK`.
  - **Fix:** bounded rule-row width in [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:389). Runtime click verification remains pending.
- **3. Timer semantics (blocked pending a truthful total-time source):** "timer counter doesn't make sense. in the first round it shouldn't count and after crossing finish line it should show difference to other karts (like +10s). and the top should have the time."
  - **Expected vs actual:** Expected: no timer before the first finish-line crossing; after crossing, show the leader’s full race time and other karts as `+seconds behind the leader`. **Actual:** current behavior prints each kart’s current-lap elapsed time, including before its first crossing. **Cause:** the live ranking uses the current-lap timer rather than total race-time/leader-gap semantics.
  - **Attempts:**
    1. Intake and clarification recorded verbatim.
    2. Owner clarified (verbatim): "Total race time: show the leader’s full race time, and show other karts as +seconds behind the leader."
    3. Confirmed [`gTimePlayerLastTouchedFinishLine`](src/code_800029B0.c:140) is updated on finish-line crossings, not a total race time.
    4. A first overlay edit used replicated GP finish times, but it did not provide total times for live Versus or unfinished karts. That edit was reverted; temporary item-use and Triple Shell diagnostics were also removed.
  - **Fix:** blocked. A truthful per-kart live total-time source or protocol field is required before implementing the requested leader time and relative gaps.
- **Related canonical entries:** the earlier Triple Green Shell diagnostic, item-rule removal report, and ranking report remain below. These newer complaints supersede any earlier assumption that the reports were already fixed.

## Triple Green Shell disappears on pickup (2026-12-30): targeted diagnostics requested
- **Complaint (verbatim):** "so i did another test and the triple green shell just gets removed upon getting it"
- **Follow-up (verbatim):** "the items disappeared, like i told you, i banned most other items and the tripple green shell just vanished after receiving it."
- **Expected vs actual:** Expected: the Triple Green Shell remains in the item window after pickup; actual: it is removed as soon as it is collected.
- **Cause:** unknown; the clearing caller has not been confirmed.
- **Attempts:**
  1. Intake recorded before code investigation.
  2. Checked the saved host rules in [`netplay/host/spaghettify.cfg.json`](netplay/host/spaghettify.cfg.json:307): no saved rule targets item ID 4 (Triple Green Shell). `ItemRule1` targets ID 7, which is Blue Spiny Shell, so that rule does not explain this complaint.
  3. Traced [`func_8007B34C()`](src/update_objects.c:2517), [`consume_item()`](src/update_objects.c:2359), [`player_use_item()`](src/racing/actors_extended.c:943), and [`use_triple_shell_item()`](src/racing/actors_extended.c:573). The item window is cleared by consumption/use, but source inspection has not established that pickup itself invokes use.
  4. Checked [`NetPuppet::SpawnHeldReplica()`](src/engine/network/NetPuppet.cpp:3552) and [`update_actor_triple_shell()`](src/racing/actors_extended.c:336). No confirmed pickup-time deletion path or fix has been identified.
  5. Repeated source inspection did not produce a confirmed root cause. No code was changed for this complaint and no build is claimed for it.
  6. Owner clarified (verbatim): "Multiplayer host race/Battle; I did not press the item button after pickup." This rules out a deliberate local item use and narrows the next check to host item-window/event handling.
  7. Owner clarified the exact reproduction: the local human kart during multiplayer Grand Prix with CPUs, and it is highly reproducible. Focus on the local item-window/CPU strategy path, not Battle or a CPU filler.
  8. Rechecked [`spawn_players_netplay_one_player()`](src/spawn_players.c:724) and [`NetPuppet::UpdatePuppets()`](src/engine/network/NetPuppet.cpp:2625): the local kart starts as `PLAYER_HUMAN`, while remote slots are converted to puppets. Inspected the later [`func_8028EF28()`](src/racing/race_logic.c:502) finish path: it sets `PLAYER_CPU` only at the third lap, not on initial pickup.
  9. Checked the exact item-use callers: [`check_player_use_item()`](src/racing/actors_extended.c:1002) requires `Z_TRIG`, while [`cpu_use_item_strategy()`](src/code_80005FD0.c:7131) is gated by `PLAYER_CPU`. The local spawn does not set that flag, so neither explains an unpressed use by itself.
  10. Targeted finding: [`TripleShellParent::shellIndices`](include/actor_types.h:323) is not initialized by [`actor_init()`](src/racing/actors.c:143) or [`use_triple_shell_item()`](src/racing/actors_extended.c:573). [`update_actor_triple_shell()`](src/racing/actors_extended.c:336) spawns children, but if it reaches `ORBIT_PLAYER`, missing entries are set to `-1`; if any invalid index reaches `SHELL_COLLISION`, it dereferences it without a bounds check. Check whether this can destroy the parent immediately during the reproducible spawn sequence before editing.
  11. Checked `D_80165888` in [`init_hud_one_player()`](src/code_8006E9C0.c:652): it is set only for mode `1` (`TIME_TRIALS`), while netplay Grand Prix uses `VERSUS` (`2`). The item-window reset branch is therefore not the explanation for the Grand Prix reproduction.
- **Fix:** pending a confirmed host-only clearing path.
- **Blocker:** loop guard reached after repeated inspection. Need a targeted diagnostic showing whether the local human kart is receiving `player_use_item()`, `consume_item()`, `BooSteal`, `Hit`, or `Stow`, and the Triple Shell parent’s state/indices at the first disappearance.
- **Approved diagnostic (verbatim):** "Add targeted logging for item use, item-window consumption, Boo/steal events, and Triple Shell parent state, then build-check it."
- **Diagnostic tasks:**
  - [x] Add gated logs for `player_use_item()`, `consume_item()`, Boo/steal, and Triple Shell parent state using the existing `NetBattleLog`/`NetBattleDebugEnabled` path. Logs cover use/consume, parent/child creation, state transition/destruction, and Boo send/receive; they are event-driven rather than per-frame.
  - [x] Run `build_check.bat`: returned `OK`.
  - [x] Reproduce multiplayer Grand Prix with CPUs; the player reports multiple examples of items vanishing.
  - [x] Inspect [`netplay/host/logs/Spaghetti Kart.log`](netplay/host/logs/Spaghetti%20Kart.log): `item use` and `item consume` are present. The logged `button=0` is not conclusive because [`check_player_use_item()`](src/racing/actors_extended.c:1002) clears `Z_TRIG` before calling [`player_use_item()`](src/racing/actors_extended.c:959).
  - [x] Added a pre-clear log in [`check_player_use_item()`](src/racing/actors_extended.c:1062) and CPU-strategy entry in [`cpu_use_item_strategy()`](src/code_80005FD0.c:7131); [`build_check.bat`](build_check.bat:1) returned `OK`.
  - [x] Restart the game with the new executable and reproduce the disappearance. The player also reports that item-rule removal still fails and that the timer should not count before the first finish-line crossing.
  - [x] Inspect the new log lines: `item use input pid=0 item=6 button=2000 type=c010` precedes `item use pid=0 item=6`, then `triple shell create`, `item consume pid=0`, and the three child spawns. `0x2000` is `Z_TRIG` (`CONT_G`), so this disappearance is controller-triggered item use, not an unpressed automatic use.
  - [x] Confirmed the input bug: [`update_controller()`](src/main.c:367) and [`freecam_update_controller()`](src/enhancements/freecam/freecam.cpp:407) treated raw bit `4` (`CONT_D`/`BTN_CDOWN`, D-pad down) as `Z_TRIG`. Removed that fallback in both paths while preserving the real `BTN_Z`/`Z_TRIG` mapping (`0x2000`). The log evidence (`button=2000` before use) is consistent with this incorrect fallback.
  - [ ] Run `build_check.bat` and retest that D-pad down no longer consumes an item.
  7. New lead: [`func_80059A88()`](src/code_80057C60.c:1046) calls [`func_80059820()`](src/code_80057C60.c:1046) immediately before [`func_8007BB9C()`](src/code_80057C60.c:1050). The netplay update path is only invoked for local screen players, so the four-entry `playerHUD` array is not by itself an explanation for the host's local kart. Inspected that preceding function: it only copies position data and does not clear the item.
  8. Checked item-box collision and item-window initialization in [`evaluate_collision_for_players_and_actors()`](src/racing/actors.c:2196), [`func_8007ABFC()`](src/update_objects.c:2344), and [`init_hud_one_player()`](src/code_8006E9C0.c:652). No host-only pickup-time deletion was confirmed. The eight-entry item-window index does not prove the reported symptom because the update path is limited to local screen players.
  9. Checked network consume/stow/replica paths in [`NetPuppet::ConsumeHeldItem()`](src/engine/network/NetPuppet.cpp:3740), [`NetPuppet::ApplyRemoteItems()`](src/engine/network/NetPuppet.cpp:4057), and [`NetPuppet::SpawnHeldReplica()`](src/engine/network/NetPuppet.cpp:3552). No confirmed path clears the local window without a use, Boo steal, handoff, or driver departure.
- **Fix:** pending a confirmed host-only clearing path.
- **Blocker:** loop guard reached. Need exact mode/map and whether the item belonged to the local human kart or a CPU filler; no further blind edits.

## New player-test reports (2026-12-30): item-rule removal and timer semantics
- **Complaint 2 (verbatim):** "i still cannot remove the item rules from the multiplayer menu"
- **Expected:** Item rules can be removed from the multiplayer host menu. **Actual:** removal still fails after the distinct-ID fix. **Cause:** unknown; re-investigate the button IDs and selection state after the other fixes are preserved.
- **Complaint 3 (verbatim):** "timer counter doesn't make sense. in the first round it shouldn't count and after crossing finish line it should show difference to other karts (like +10s). and the top should have the time."
- **Expected:** No lap timer before the first finish-line crossing; after crossing, show the leader’s time and the other karts’ relative gap. **Actual:** the timer behavior is incorrect. **Cause:** under investigation; the previous current-lap display needs to be replaced with the requested finish-line semantics.

## Thunderbolt hit-feed request (2026-12-30)
- **Complaint (verbatim):** "show the thunderbolt in hit feed log in top right, who hit "everyone" with thunderbolt"
- **Expected:** The existing top-right hit feed announces which player or CPU kart used Thunderbolt and that they hit everyone with it.
- **Actual:** Thunderbolt strikes are replicated, but no corresponding hit-feed announcement is emitted.
- **Key findings:** [`NetBroadcastThunder()`](src/engine/network/NetPuppet.cpp:302) sends the replicated `Use` event with the attacker's lobby slot. [`NetPuppet::ApplyRemoteItems()`](src/engine/network/NetPuppet.cpp:4084) applies Thunderbolt on other machines. [`BattleSlotDisplayName()`](src/engine/network/NetPuppet.cpp:354) already formats human and CPU names, and [`DrawFeedBanners()`](src/port/ui/NetOverlay.cpp:1405) renders the existing feed at the top right.
- **Fix:** added one feed announcement in [`NetBroadcastThunder()`](src/engine/network/NetPuppet.cpp:303) for local use and one in [`NetPuppet::ApplyRemoteItems()`](src/engine/network/NetPuppet.cpp:4087) for replicated remote use. Both use [`BattleSlotDisplayName()`](src/engine/network/NetPuppet.cpp:357) and the existing top-right [`DrawFeedBanners()`](src/port/ui/NetOverlay.cpp:1405), producing `NAME hit everyone with Thunderbolt`. The existing ownership/echo filter prevents the attacker's relayed event from producing a second announcement.
- **Status:** fixed in code, build and self-checks passed; in-game feed verification pending.

## New player-test reports (2026-12-30)

### Report 1 — item-rule removal (2026-12-30): fixed in code, runtime verification pending
- **Complaint (verbatim):**
  1. i can remove the maps but not the item rules.
- **Expected:** Item rules can be removed in the same way as maps.
- **Actual:** The user can remove maps but cannot remove item rules.
- **Cause:** Confirmed as the same duplicate ImGui ID issue as Bug 1 above: both host-window loops used row-index `PushID` scopes and an identical `X` button label, so map and item-rule deletion controls could collide.
- **Attempts:**
  1. Intake recorded; no code investigation yet.
  2. Inspected [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:389): the X button erases the local vector and calls [`NetSession::SetItemRules()`](src/engine/network/NetSession.cpp:1528); the setter accepts zero rules, clears storage, saves config, and sends a lobby snapshot. [`HostGame()`](src/engine/network/NetSession.cpp:114) reloads saved rules, but the save path clears unused keys. No root cause confirmed yet; checking the current uncommitted diff and UI context.
  3. Compared this report with the earlier Bug 1 entry and the existing uncommitted diff. The required fix is already present and must be preserved: `X##ItemRule` and `X##GrandPrixMap` give the two deletion controls distinct ImGui IDs in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:447) and [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:917). No additional source edit is needed for this report; build check and runtime click verification remain.
  4. Ran [`build_check.bat`](build_check.bat): output `OK`, exit code 0. Runtime click verification remains pending.
- **Fix:** Existing distinct ImGui IDs in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:447), preserved unchanged. See Bug 1 above for the canonical analysis. Build checked; runtime verification pending.

### Report 2 — Thunderbolt availability and denial (2026-12-30): in progress
- **Complaint (verbatim):**
  2. so in the last test i barely had a thunderbolt at all, even though i set it a 100% and no cooldown. it also once denied the thunderbolt.
- **Expected:** With Thunderbolt set to 100% and no cooldown, it should be available without an unexpected denial.
- **Actual:** The user barely had a Thunderbolt despite those settings, and it was denied once.
- **Cause:** Confirmed in [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219): the default item table rolls first, and a custom rule is looked up only for that already-rolled item. Thus a Thunderbolt rule cannot make Thunderbolt replace another rolled item, and a 100% Thunderbolt rule cannot increase its frequency. Separately, [`random_int()`](src/racing/math_util.c:1038) can return its inclusive upper bound, while [`ItemRuleApplies()`](src/engine/network/NetProtocol.h:1343) uses `roll < rankWeight`; therefore a roll of 100 is denied even at 100%. [`ItemCooldownOpen()`](src/engine/network/NetProtocol.h:1352) explicitly opens when `seconds == 0`, so the reported no-cooldown setting does not explain the denial.
- **Attempts:**
  1. Intake recorded; no code investigation yet.
  2. Traced [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219), [`ItemRuleApplies()`](src/engine/network/NetProtocol.h:1343), and [`ItemCooldownOpen()`](src/engine/network/NetProtocol.h:1352). The rule is a post-roll filter, not an override of the default table; this explains why 100% does not increase Thunderbolt frequency. Next verify the table roll API and existing item-rule tests before choosing the smallest correction.
  3. Verified [`random_int()`](src/racing/math_util.c:1038) divides by 65535 and can return the inclusive upper bound. The existing item-rule design explicitly reuses the base weighted roll and adds filtering, so the 100% boundary defect is real but the scarcity complaint also depends on the intended filter semantics. Checking the actual caller and RNG implementation before editing.
  4. Changed only the Report 2 caller in [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219) from `random_int(100)` to `random_int(99)`, so the existing `roll < rankWeight` predicate receives `0..99` and a 100% rule cannot be denied by the inclusive upper bound. The per-kart cooldown and post-roll rule design are unchanged. [`build_check.bat`](build_check.bat) returned `OK` (exit code 0). The separate frequency semantics remain under review.
  5. Inspected the saved host rule in [`netplay/host/spaghettify.cfg.json`](netplay/host/spaghettify.cfg.json:310): Thunderbolt has rank weights 100/0/0/0/0/50/100/100 and zero cooldown. The active human table gives Thunderbolt only 15%, 20%, and 20% at ranks 6–8. Because [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219) filters the base roll afterward, those settings produce at most 7.5–20%, not the configured drop chances. Confirmed this is the remaining root cause for the scarcity symptom; the inclusive-RNG edit alone is insufficient.
- **Owner clarification (verbatim):** "keep it normal. if it is 100%, it doesn't mean it drops EVERY time, there are other items too with drop rate. just increase the likelyhood to get that item."
- **Decision:** Rank percentages adjust an item’s relative weight inside the normal item table. They do not guarantee an item and are not post-roll acceptance filters. Items without custom rules keep their default behavior. Multiple custom rules must be applied as weight adjustments to the same roll, not as independent post-roll denials.
- **Attempts (continued):**
  7. Added [`RandomItemTable::RollWithOverrides()`](src/engine/RandomItemTable.cpp:45), which copies the registered table, applies custom weights without mutating defaults, excludes zero-weight entries, and leaves unruled items at their normal weights. [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219) now builds those overrides before rolling instead of filtering an already-rolled item. Offline and CPU rolls still use [`RandomItemTable::Roll()`](src/engine/RandomItemTable.cpp:41).
  8. The first implementation edit to [`RandomItemTable.cpp`](src/engine/RandomItemTable.cpp) did not apply because the exact search text differed; the function was then applied successfully after rereading it. [`build_check.bat`](build_check.bat) subsequently returned `OK`, including `ALL NET SELF-CHECKS PASSED` and the TCP self-check. Runtime frequency and denial behavior remain unverified.
- **Fix:** rule-aware weighted roll in [`RandomItemTable::RollWithOverrides()`](src/engine/RandomItemTable.cpp:45) and [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219): custom rules replace/add weights before selection, unruled items retain default weights, and zero-weight entries are excluded. The per-kart cooldown and Ban checks remain after selection.
- **Status:** fixed in code, build and self-checks passed; in-game frequency/denial verification pending.

### Report 3 — duplicate and incorrect lap-time display (2026-12-30): fixed in code, build checked; runtime verification pending
- **Complaint (verbatim):**
  3. this is awful, it shows 2 times now, one lap time and one weird +- time of presumed difference. this does not work in the first round, it is meant per lap. please fix this
- **Expected:** Per-lap timing should work without a duplicate lap-time/relative-gap display, including in the first round.
- **Actual:** Two times are shown: one lap time and one weird `+-` time of presumed difference; it does not work in the first round, and the intended behavior is per lap.
- **Cause:** the previous ranking edit added a leader-relative gap column using finish-line timestamps. `gTimePlayerLastTouchedFinishLine` is only set on a finish-line crossing, so using it directly also displayed zero during the first lap.
- **Attempts:**
  1. Intake recorded; no code investigation yet.
  2. Inspected [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1609): it renders `lapText`, then a finish-line timestamp, then a leader-relative `+gap`. The added gap column explains the duplicate time-like display and the meaningless first-round values.
  3. Removed the added gap column and its width/layout state. Changed the remaining time value to `gCourseTimer - gTimePlayerLastTouchedFinishLine[row.pid]`, the current lap elapsed time, clamped at zero. This uses the existing per-player timestamp without indexing the four-entry `playerHUD` array and works before the first crossing when that timestamp is zero.
- **Fix:** one current-lap time value in [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1651); no leader-relative gap column.
- **Status:** fixed in code, build and self-checks passed; in-game first-lap and later-lap display verification pending.

### Report 4 — CPU-test Thunderbolt denial (2026-12-30): fixed in code, build checked; runtime verification pending
- **Complaint (verbatim):**
  4. i'm not sure about that, or when if doesn't work, my thunderbolt got denied in my cpu test
- **Expected:** Thunderbolt should not be denied unexpectedly during a CPU test; the reporting user is uncertain about the conditions.
- **Actual:** The user reports that their Thunderbolt was denied in a CPU test.
- **Owner clarification (verbatim):**
  - "Offline Grand Prix against CPU opponents, rank 8, with no item-rule cooldown."
  - "Multiplayer with CPU filler karts, rank 8, with the host’s Thunderbolt rule active."
- **Cause:** under investigation. The normal CPU table has Thunderbolt only at rank 8 with weight 1 out of 100 total weight, so CPU scarcity at other ranks is expected from the registered defaults. The multiplayer condition may instead involve host rules not being applied to CPU filler rolls.
- **Attempts:**
  1. Intake recorded; no code investigation yet.
  2. Inspected [`RegisterCPUItemTable()`](src/engine/registry/RegisterItemTables.cpp:113): Thunderbolt appears only at `RANK_EIGHT`, weight 1 of 100. [`RaceManager_GetRandomCPUItem()`](src/engine/RaceManager.cpp:269) uses that table directly and does not apply host human-item rules. [`cpu_decisions_branch_item()`](src/code_80005FD0.c:7048) does not deny Thunderbolt itself.
  3. Owner supplied both offline and multiplayer CPU-test conditions above.
  4. Confirmed the multiplayer CPU path: [`cpu_use_item_strategy()`](src/code_80005FD0.c:7131) calls [`RaceManager_GetRandomCPUItem()`](src/engine/RaceManager.cpp:269), which rolls the CPU table directly and never applies the host's rules or per-kart cooldown timestamps. Offline CPU behavior is unchanged.
- **Fix:** [`RollItemForPlayer()`](src/engine/RaceManager.cpp:207) now shares the Report 2 rule-aware weighted roll and award bookkeeping. [`RaceManager_GetRandomCPUItem()`](src/engine/RaceManager.cpp:275) uses it only on the host; offline and client-side CPU rolls retain their normal table behavior. [`cpu_use_item_strategy()`](src/code_80005FD0.c:7131) supplies the CPU player ID. [`build_check.bat`](build_check.bat) returned `OK`, including all net and TCP self-checks. Runtime verification remains pending.

### Report 5 — obsolete Apply thunderbolt balance relict (2026-12-30): fixed in code, runtime verification pending
- **Complaint (verbatim):**
  5. what is "Apply thunderbolt balance" relict from older patches?` remove that we handle that via item settings and DEFAULTS
- **Expected:** The obsolete `Apply thunderbolt balance` button/relict is removed; balance is handled through item settings and DEFAULTS.
- **Actual:** The user finds an old `Apply thunderbolt balance` relict from older patches confusing.
- **Cause:** the Thunderbolt-only block in [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:389) still injected an old preset through a dedicated button instead of leaving configuration to the existing sliders/defaults.
- **Attempts:**
  1. Intake recorded; no code investigation yet.
  2. Confirmed this is the only occurrence of `Apply thunderbolt balance` in source and removed the entire Thunderbolt-only block, preserving the rank sliders, default percentages, and cooldown controls.
- **Fix:** deleted the obsolete preset button and its text from [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:485).
- **Status:** fixed in code, [`build_check.bat`](build_check.bat) returned `OK`; runtime UI verification pending.

## Verbatim intake (owner order 2026-12-29)

```text
1. conflicting ids with maps and items. when in multiplayer host menu, when trying to delete a map it conflicts with the item rule somehow.
2. item limit doesn't seem to work properly. i limited the thunderbolt globally to 30 seconds, but had thunderbolts way more often.
3. show time of the top player in the ranking and then relative to the other people the seconds they are behind, like +36s
4. items get deleted on receiving. you get a item box, get the item, and its just gone a second later.
```

## Bug 1 — map deletion conflicts with item rules (2026-12-29): fixed in code, runtime verification pending
- **Complaint (verbatim):** "conflicting ids with maps and items. when in multiplayer host menu, when trying to delete a map it conflicts with the item rule somehow."
- **Expected vs actual:** Expected: deleting a map affects only that map and does not alter item rules; actual: the host reports a conflict between map deletion and item rules, with the exact interaction still to be reproduced.
- **Cause:** [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:389) and the Grand Prix map loop in [`DrawSessionWidgets()`](src/port/ui/MultiplayerWindow.cpp:861) both push only the row index and then create an `X` button. In the same host window, equal row indices therefore produce identical ImGui IDs for item-rule and map deletion buttons.
- **Attempts:**
  1. Traced both loops and their `PushID`/`SmallButton("X")` calls in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:437) and [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:885). Confirmed the duplicate ID scope.
  2. Changed the item-rule button to `X##ItemRule` and the map button to `X##GrandPrixMap` in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:447), preserving the visible `X` label while separating their ImGui IDs. [`build_check.bat`](build_check.bat) returned `OK`; runtime click verification remains pending.
- **Fix:** distinct ImGui IDs for item-rule and map deletion buttons in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:447).

## Owner simplification (2026-12-30): discard the failed host-authoritative attempt
- **Request (verbatim):** "scratch it all, remove the global authorative timer, only keep the kart one. remove all code remains of that wrong attempt"
- **Decision:** Remove the failed request/grant implementation and the global cooldown path. Keep only the per-kart cooldown and preserve the separate Bug 1 ImGui ID fix and previously committed persistence work.
- **Result:** the failed request/grant symbols are absent from source. The global slider, runtime global cooldown check, and global award timestamp store are removed. `globalSeconds` remains only as an ignored wire/config compatibility field in [`ItemRule`](src/engine/network/NetProtocol.h:536). Per-kart timestamps and cooldown checks remain in [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219) and [`NetSession::ItemAwardTimeMs()`](src/engine/network/NetSession.cpp:1016). [`build_check.bat`](build_check.bat) returned `OK` after these changes; runtime verification remains pending.

## Bug 2 — global Thunderbolt limit is not enforced (2026-12-29): superseded; rollback requested
- **Complaint (verbatim):** "item limit doesn't seem to work properly. i limited the thunderbolt globally to 30 seconds, but had thunderbolts way more often."
- **Expected vs actual:** Expected: the global 30-second Thunderbolt rule is enforced; actual: Thunderbolts were awarded more frequently than that rule allows.
- **Cause:** award bookkeeping is distributed, but [`NetSession::HandleEventPacket()`](src/engine/network/NetSession.cpp:2072) applies the client peer/slot check on every peer. Clients do not restore peer IDs in [`NetSession::HandleLobby()`](src/engine/network/NetSession.cpp:1404), so relayed awards for other slots can be discarded and their global cooldown timestamps remain stale. [`RaceManager_GetRandomCPUItem()`](src/engine/RaceManager.cpp:260) also bypasses item rules and award bookkeeping for CPU karts.
- **Attempts:**
  1. Traced [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219) through [`ItemCooldownOpen()`](src/engine/network/NetProtocol.h:1351), [`NetSession::ItemAwardTimeMs()`](src/engine/network/NetSession.cpp:1016), and [`NetSession::RecordItemAward()`](src/engine/network/NetSession.cpp:1023). The global check uses the shared item timestamp and the 30-second value in milliseconds.
  2. Confirmed the relay validation and lobby peer-ID behavior in [`NetSession.cpp`](src/engine/network/NetSession.cpp:1404) and [`NetSession.cpp`](src/engine/network/NetSession.cpp:2072); confirmed the CPU roll bypass in [`code_80005FD0.c`](src/code_80005FD0.c:7165).
  3. Restricted sender/slot validation to the host receiving client packets in [`NetSession::HandleEventPacket()`](src/engine/network/NetSession.cpp:2072). Clients now accept valid host-relayed awards for other karts, keeping their global timestamps current. [`build_check.bat`](build_check.bat) returned `OK`.
  4. Traced [`RaceManager_GetRandomCPUItem()`](src/engine/RaceManager.cpp:260) to [`cpu_decisions_branch_item()`](src/code_80005FD0.c:7048): it selects a CPU strategy, not an item-box award, so it must not be changed as a cooldown fix. Traced the actual item-window grant in [`func_8007AFB0()`](src/update_objects.c:2388) and [`func_8007B34C()`](src/update_objects.c:2517), including the human-only item-box collision handler in [`evaluate_collision_for_players_and_actors()`](src/racing/actors.c:2196).
  5. Found a remaining design problem: each kart owner rolls locally and broadcasts an award notification, so another kart can roll during network latency before the global cooldown arrives. The local timestamp comparison is correct, but it does not guarantee one race-wide 30-second interval. A host-authoritative award/cooldown design needs investigation; no further code changed in this attempt.
  6. Started the host request/grant state in [`NetSession.h`](src/engine/network/NetSession.h:336), [`NetSession.cpp`](src/engine/network/NetSession.cpp:1011), and [`NetProtocol.h`](src/engine/network/NetProtocol.h:53). Diff review found the implementation incomplete: owner requests are not sent, the grant request ID is placed in `extra` instead of `x`, the host does not process its own grant, and the cooldown clock is truncated to 8 bits. No build or runtime verification was claimed for this attempt.
  7. Rolled back the incomplete host-grant edit in [`NetProtocol.h`](src/engine/network/NetProtocol.h), [`NetSession.cpp`](src/engine/network/NetSession.cpp), and [`NetSession.h`](src/engine/network/NetSession.h) before restarting. The rollback preserves the separate Bug 1 UI fix and all committed persistence work; no build or runtime result is claimed for the discarded attempt.
  8. Protocol restart step: bumped the protocol to 41, documented `Pickup`/`Award` request and grant fields, added [`ItemResponseMatchesRequest()`](src/engine/network/NetProtocol.h:1366), and added a focused request/grant validation self-check in [`net_selfcheck.cpp`](tests/net_selfcheck.cpp:1441). [`build_check.bat`](build_check.bat) returned `OK`. Session and item-window behavior are not changed by this step.
  9. Added [`ItemRuleAllowsAward()`](src/engine/network/NetProtocol.h:1357) and cooldown assertions. Build failed at [`net_selfcheck.cpp`](tests/net_selfcheck.cpp:1485): the test had changed rank 4’s weight to 25 but still expected rank 4 (`rank == 3`) to be disallowed. This is a test setup error, not a validator failure. Corrected the assertion to use the still-zero-weight rank 5; [`build_check.bat`](build_check.bat) then returned `OK`.
 10. Session implementation in [`NetSession.h`](src/engine/network/NetSession.h:336) and [`NetSession.cpp`](src/engine/network/NetSession.cpp:1010) added local request creation, host table rolls, cooldown checks, and grant responses. [`build_check.bat`](build_check.bat) returned `OK`, but review found grant-consumption bugs: grants could be returned repeatedly, host requests remained marked pending, and duplicate requests were not deduplicated. These are not runtime-verified.
 11. Restart design: reuse [`RaceManager_GetRandomHumanItem()`](src/engine/RaceManager.cpp:207) for the host's table roll and the existing [`EventPayload`](src/engine/network/NetProtocol.h:707) fields. `Pickup` carries slot, rank, and request ID; `Award` carries the granted item, owner slot, and request ID. Keep one pending request per owner, reject stale/duplicate responses, and hold the item-window state while waiting. Offline rolls stay local.
 12. Whole-diff audit found the remaining blocking flaw: [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219) converts the pending sentinel to `ITEM_NONE`, so [`func_8007B34C()`](src/update_objects.c:2517) advances the item window instead of holding it for the host response. The host also clears request state before duplicate requests can be distinguished. Corrected design for the next attempt: preserve a distinct pending return value, hold item-window state 6 while pending, keep only client-side pending request state, and use host award IDs for request deduplication. No runtime result claimed.
 13. Preserved the pending sentinel through [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219) and added the item-window hold. Build passed, but review found a second truncation: assigning the sentinel to the 8-bit [`Object::textureListIndex`](src/update_objects.c:2576) produces `255` before the `-1` check. The next edit checks the signed return value in a local variable before assigning it to the object.
 14. Coherent redesign after the whole-diff audit: host-local rolls are synchronous; clients keep exactly one pending `Pickup` request and consume one matching `Award`; the host tracks pending request IDs, completed IDs, and the last grant for duplicate responses. Other clients use grants only for cooldown bookkeeping. Item-window state 6 should return before the common update tail while pending. Offline rolling remains in [`RaceManager_GetRandomHumanItem()`](src/engine/RaceManager.cpp:207).
 15. Loop guard: several attempts fixed individual symptoms but the request/grant lifecycle remains unsafe and unverified. Remaining review findings include pending item-window tail execution, overwrite of pending host requests, and grant consumption/state mismatches. [`build_check.bat`](build_check.bat) returned `OK`, but this is not runtime confirmation. Bug 2 needs an owner decision: roll back the uncommitted Bug 2 implementation and retain Bug 1, or continue with a fresh request/grant design.
- **Status:** owner approved host-authoritative item requests and grants on 2026-12-29. The relay correction is built but is not sufficient by itself. Implement a host request/grant path with pending item-window state, then build and verify the 30-second global cooldown in multiplayer. The existing `Pickup` enum value is only a declaration and has no implementation.
- **Approved design:** the kart owner requests an item roll; the host validates the replicated item rule and host-side global/per-kart cooldown, rolls the item, records the authoritative award, and returns the grant to the owner. The owner applies the granted item to its real item window. Offline behavior remains unchanged.

## Bug 3 — ranking needs leader time and relative gaps (2026-12-29): open
- **Complaint (verbatim):** "show time of the top player in the ranking and then relative to the other people the seconds they are behind, like +36s"
- **Expected vs actual:** Expected: the ranking shows the leader's time and each other player's delay relative to the leader, formatted like `+36s`; actual: this presentation was reported as missing or incorrect after multiplayer testing.
- **Cause:** under investigation. The live ranking currently formats `gTimePlayerLastTouchedFinishLine[row.pid]` in [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1651). That is the kart's last finish-line timestamp, not the leader's current elapsed race time, and there is no relative-gap calculation. Finished-kart times are available through [`NetSession::GpFinishTimeCs()`](src/engine/network/NetSession.h:243), but most live rows have not finished.
- **Key findings:**
  - [`CollectRows()`](src/port/ui/NetOverlay.cpp:1349) sorts rows by the host-stamped live rank and retains each row's engine `pid`.
  - [`gTimePlayerLastTouchedFinishLine`](src/code_800029B0.c:140) is indexed by engine player ID and is already safe for all eight karts; `playerHUD` is not suitable for this purpose.
  - [`GpFormatTime()`](src/engine/network/NetProtocol.h:907) formats centiseconds as `M:SS.CC`; a new gap format may be needed for the requested `+36s` presentation.
- **Attempts:**
  1. Traced the live ranking, `gTimePlayerLastTouchedFinishLine`, and `GpFormatTime()` in [`NetOverlay.cpp`](src/port/ui/NetOverlay.cpp:1349) and [`NetProtocol.h`](src/engine/network/NetProtocol.h:907). Confirmed the current row shows each kart's finish-line timestamp but has no leader-relative gap.
  2. Added a leader timestamp reference and a gap column in [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1609), formatting non-leader rows as `+N.NNs`. [`build_check.bat`](build_check.bat) returned `OK`. Runtime visual verification and confirmation that the projected timestamp difference matches the requested meaning of “seconds behind” remain pending.
- **Fix:** leader timestamp plus relative gap column in [`NetOverlayWindow::Draw()`](src/port/ui/NetOverlay.cpp:1609). Build checked; runtime visual verification pending.

## Crash during Bug 4 diagnostic reproduction (2026-12-30): open
- **Complaint (verbatim):** "tried to test the item disappearing bug and it crashed"
- **Expected vs actual:** Expected: the game remains running and the new Battle diagnostics identify the item-window clearing caller; actual: the game crashed during the attempted reproduction.
- **Evidence:** [`netplay/host/logs/Spaghetti Kart.log`](netplay/host/logs/Spaghetti%20Kart.log) contains an exception at 01:35:16.369 with `CM_GetActor()` in [`src/port/Game.cpp`](src/port/Game.cpp:775) called from [`NetPuppet::ReleaseHeldReplica()`](src/engine/network/NetPuppet.cpp:3643), reached through [`NetPuppet::ApplyRemoteItems()`](src/engine/network/NetPuppet.cpp:3933).
- **Cause:** unchecked parent-actor indices in [`NetPuppet::ReleaseHeldReplica()`](src/engine/network/NetPuppet.cpp:3643). A stale/out-of-range parent index reaches `GET_ACTOR`/`CM_GetActor`, which throws `GetActor() index out of bounds`.
- **Attempts:**
  1. Inspected the workspace-root log, which had no crash details, then read the host and client current logs identified by the owner.
  2. Rolled back only the new diagnostic instrumentation in [`src/update_objects.c`](src/update_objects.c) and [`src/racing/actors_extended.c`](src/racing/actors_extended.c); the other uncommitted fixes remain and [`build_check.bat`](build_check.bat) passes.
  3. Confirmed the failing shell-parent lookup at [`NetPuppet.cpp`](src/engine/network/NetPuppet.cpp:3716) and identified the sibling banana-parent and elder lookups in the same function. Next: validate indices before every parent lookup in that shared function.
  4. Added `CM_GetActorSize()` bounds checks to the banana parent, banana elder, and shell-parent lookups in [`NetPuppet::ReleaseHeldReplica()`](src/engine/network/NetPuppet.cpp:3643). [`build_check.bat`](build_check.bat) returned `OK`; runtime reproduction remains pending.
- **Fix:** bounds-check all parent/elder actor indices in [`NetPuppet::ReleaseHeldReplica()`](src/engine/network/NetPuppet.cpp:3643), preventing stale remote item events from reaching the throwing `CM_GetActor()` path.
- **Status:** fixed in code, build checked; runtime verification pending.

## Bug 4 — collected items disappear shortly after receipt (2026-12-29): open
- **Complaint (verbatim):** "items get deleted on receiving. you get a item box, get the item, and its just gone a second later."
- **Expected vs actual:** Expected: an item collected from a box remains available to its owner; actual: the item disappears approximately one second after receipt.
- **Runtime reproduction detail (verbatim, owner):** "in high 8 player battle mode, the items seemed to disappear on clients and sometimes also as the host. it does not have to do anything with with who kept it or the ghost item. the item actually got selected by the item box in top center and then disappeared (like a second after being selected)"
- **Reproduction scope:** 8-player Battle mode; clients and sometimes host; top-center item window; item appears selected for about one second and then disappears. Not related to item ownership or ghost-item behavior.
- **Cause:** under investigation. The item-window grant is in [`func_8007AFB0()`](src/update_objects.c:2388) and the state machine in [`func_8007B34C()`](src/update_objects.c:2517). Held-item replication uses `Equip`, `Use`, `Hit`, `Stow`, and `Consume` events in [`NetPuppet::ApplyRemoteItems()`](src/engine/network/NetPuppet.cpp:3933). The owner’s reproduction specifically places the failure in the 8-player Battle top-center item window, not in ownership or ghost-item handling.
- **Attempts:**
  1. Traced the item-box receive path through [`func_8007ABFC()`](src/update_objects.c:2344), [`func_8007AFB0()`](src/update_objects.c:2388), and [`func_8007B34C()`](src/update_objects.c:2517), then checked [`consume_item()`](src/update_objects.c:2359) and [`player_use_item()`](src/racing/actors_extended.c:943). The receive path only queues an override; the window later assigns the granted item.
  2. Traced [`NetPuppet::SyncItems()`](src/engine/network/NetPuppet.cpp:3385) and [`NetPuppet::ApplyRemoteItems()`](src/engine/network/NetPuppet.cpp:3933). The remote `Equip`/`Use`/`Stow`/`Consume` paths operate on held actors, while `Award` only updates cooldown bookkeeping; no direct window deletion was found there.
  3. Checked the item-window layouts in [`objects.h`](include/objects.h:14), controller/button handling, snapshot item mirroring, and the pre-netplay source history. No code change has been made for Bug 4, and no runtime result is claimed.
  4. Traced the Battle tick order in [`NetPuppet::Tick()`](src/engine/network/NetPuppet.cpp:1285): puppet updates and item events run during the same racing tick as the engine’s item logic. [`cpu_use_item_strategy()`](src/code_80005FD0.c:7131) is gated by `PLAYER_CPU`, while [`NetPuppet::UpdatePuppets()`](src/engine/network/NetPuppet.cpp:2632) strips both `PLAYER_CPU` and `PLAYER_HUMAN` from remote karts. This makes an ownership/cadence review necessary, but no code change has been made yet.
  5. New focused lead: Battle-specific eight-kart spawn/input timing. [`spawn_players_netplay_battle()`](src/spawn_players.c:789) makes only grid player 0 human and initially marks slots 1–7 as CPU filler; [`func_8007B34C()`](src/update_objects.c:2517) mirrors `object->type` into `currentItemCopy` every update and can call [`consume_item()`](src/update_objects.c:2359) when the window’s timer/animation state requests it; [`check_player_use_item()`](src/racing/actors_extended.c:1002) gates use on `PLAYER_HUMAN` and a cleared `PLAYER_START_SEQUENCE`. The one-second delay is not yet explained: a stale use press, a window-state timer, or filler/remote ownership could each produce a clearing path. No cause is confirmed and no code changed in this attempt.
  6. Added toggleable Battle diagnostics to [`func_8007AFB0()`](src/update_objects.c:2405), [`consume_item()`](src/update_objects.c:2368), [`player_use_item()`](src/racing/actors_extended.c:952), and the window consumption branch in [`func_8007B34C()`](src/update_objects.c:2678). The logs are gated by `gNetBattleDebug` and distinguish a grant, a normal use request, and a window-timer consumption request. [`build_check.bat`](build_check.bat) returned `OK`; this is diagnostic instrumentation, not a confirmed fix.
- **Fix:** the new diagnostics were rolled back after the crash report; no Bug 4 behavior change or diagnostic instrumentation remains. The crash requires a stack trace or crash log before further changes.

## Tasks
- [x] 1. Investigate, fix, and build-check the map/item-rule deletion conflict (runtime click verification pending).
- [x] 2. Roll back the failed host-authoritative request/grant attempt and remove the global cooldown path while retaining per-kart cooldown.
- [x] 3. Implement and build-check leader time and relative ranking gaps (visual verification pending).
- [x] 4. Add and then roll back gated Battle item-window diagnostics after the runtime crash; [`build_check.bat`](build_check.bat) passes again.
- [x] 5. Obtain the crash stack trace and fix the unchecked actor-parent access in [`NetPuppet::ReleaseHeldReplica()`](src/engine/network/NetPuppet.cpp:3643); runtime verification pending.
- [x] 6. Fix Reports 1–5 with build checks; leave in-game verification to the player.
- [x] 7. Run final checks and update this plan; leave changes uncommitted unless explicitly requested.

## Next step
Run the player checks for Reports 1–5 with the rebuilt game, then return to the separate unresolved item disappearing after pickup symptom. Do not restart the discarded item request/grant work or commit these changes automatically.

## Open questions / blockers
- Bug 1’s runtime click verification remains pending.
- Bug 2 is superseded by the owner’s simplification; global cooldown is removed, per-kart cooldown remains, and multiplayer runtime verification is still pending.
- No commit or push is authorized for these new bugfixes by the current request.
