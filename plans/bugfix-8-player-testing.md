# Plan: 8-player multiplayer bug fixes

## Goal
Resolve and verify the bugs reported after extensive testing with eight human players. Each complaint is investigated, fixed or verified, checked with `build_check.bat`, and documented in order.

## Decisions
- Use the user's original report as the canonical bug list.
- Handle the complaints sequentially in the numbered order given.
- Do not commit changes automatically.

## Report context (verbatim)
there are several bugs i would like to report after extensive 8 human player testing:

## Bugs

### 0. Item balancing with eight players (build checked; runtime verification pending)
- **Complaint (verbatim):**
  0. item balancing with 8 players should be revised, especially the "flash"/thunder item should have at least a countdown. sometimes i get it when i'm second place. i know the grand prix is balanced around 2 players, but scale this up to 8. 2 place does not award such a high item, it can be after like 6th place.
- **Cause:** The registered human Grand Prix table gives second place a 5% thunderbolt chance and third place 5%, while lower places have up to 20%. The versus-2P table also gives second place 15%. Network versus races currently fall back to the Grand Prix tables. Thunderbolt use sets `LIGHTNING_STRIKE_TRIGGER` immediately on every other kart, and the replicated item-event path does the same, so there is no countdown.
- **Attempts:**
  1. Traced item selection from `update_objects.c` through `RaceManager_GetRandomHumanItem()`/`RandomItemTable::Roll()` and compared the registered rank tables. Confirmed rank-indexed weights and the network Grand Prix fallback; no code changed yet.
  2. Traced `use_thunder_item()`, `apply_triggers()`, and the remote thunder item-event handler. Confirmed instantaneous strikes in both local and replicated paths; no code changed yet.
  3. Added a per-player `thunderCountdown` field, reset it on spawn, delayed local thunder triggers by 60 logic ticks, and moved the netplay versus table fallback into an earlier branch in `RaceManager.cpp`. **Result:** partial; the replicated thunder handler still fires immediately and the second-place thunderbolt weight is unchanged, so this is not a complete fix.
  4. Reverted the redundant table-selection edit. Added a shared `THUNDER_COUNTDOWN_TICKS` constant, made local and replicated thunder schedule the same per-player countdown, and limited strike release to the kart owner. Removed thunderbolt from ranks two through five in the eight-rank human Grand Prix table. **Result:** initial code complete; first build produced the executable but its final self-check output was lost when the terminal closed. Reran `build_check.bat`; `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
- **Fix:** Added a three-second thunder warning shared by local and replicated use, owner-only strike release, spawn reset, an on-screen countdown, and thunderbolt restricted to sixth through eighth in the eight-rank human table. Runtime eight-player verification remains pending.
- **Status:** fixed in code, build checked; runtime verification pending

### 1. Escape overlay scaling (build checked; visual verification pending)
- **Complaint (verbatim):**
  1. if you press escape and get the overlay menu, the ranking box is way to big and also the hit feed is way to big, it seems that the zoom i requested for the menu zooms everything.
- **Cause:** `Menu::DrawElement()` changes `FontGlobalScale` and pushes larger fonts. On its normal exit it popped those fonts before restoring the old global scale. ImGui's `PopFont()` recalculates font size using the still-enlarged scale, leaving later HUD windows with the menu zoom.
- **Attempts:**
  1. Traced Escape handling in `SpaghettiGui.cpp`, menu scaling in `Menu.cpp`, and ranking/feed sizing in `NetOverlay.cpp`. No code changed yet.
  2. Checked the build's ImGui implementation: `PopFont()` and window changes recalculate `FontSize` from `FontBaseSize`; `CalcFontSize()` includes global scale. Restored `FontGlobalScale` before popping the menu fonts in `Menu.cpp`. **Result:** targeted cleanup-order fix applied; `build_check.bat` then completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
- **Fix:** Restore the previous global font scale before the menu's font pops, so subsequent ranking/hit-feed windows use the previous scale.
- **Status:** fixed in code, build checked; visual verification pending

### 2. Ranking overlay size and controls (follow-up open)
- **Complaint (verbatim):**
  2. the ranking overlay is way to big, it should be sizeable, toggable and in general not as big and more subtle in the edge. it should be closable with a controller button combination, but also with mouse, it should be resizeable with mouse.
- **Follow-up complaint (verbatim):**
  the ranking windows is WAY TOO SMALL. make it reasonably big, scale it to full size, cap the length of the name, but it should be big enough to read, not jus the first few name.
- **Expected:** a full-size, readable ranking window with all rows visible and player names capped to a readable length.
- **Actual:** the ranking window is too small; only the first few names are readable.
- **Second follow-up complaint (verbatim):**
  default size is still too small, make it appropriate, to the player count (including cpu) , cap the name size though to like 10 characters
- **Expected (second follow-up):** the default ranking-window size should be appropriate to the player count, including CPU karts, with displayed names capped at about 10 characters.
- **Actual (second follow-up):** the default ranking window is still too small.
- **Third follow-up complaint (verbatim):**
  it is too much space, per default, probaly half it
- **Expected (third follow-up):** reduce the default ranking-window space by approximately half while retaining the 10-character name cap and mouse resizing.
- **Actual (third follow-up):** the default ranking window occupies too much screen space; the owner supplied a screenshot showing the large panel.
- **Fourth follow-up complaint (verbatim):**
  did you do something? still the same issue, BUT i cannot make the window any smaller than this
- **Expected (fourth follow-up):** the ranking window must actually honor a smaller default size and allow the owner to shrink it further.
- **Actual (fourth follow-up):** the window remains the same size and the owner cannot resize it smaller; the owner supplied another screenshot showing the ranking and points content filling the panel.
- **Cause:** The previous default-height edits did not address the effective window constraints. The large minimum size and content auto-fit could still force the panel to remain large even after reducing the requested default height.
- **Fifth follow-up complaint (verbatim):**
  ok the width is now correct, but the DEFAULT height can be higher. it should show everything by default, even the points, but keep the scaling, scrolling, resizing.
- **Expected (fifth follow-up):** use a taller default height that shows all ranking and points content by default, while retaining scaling, scrolling, and resizing.
- **Actual (fifth follow-up):** the width is now correct, but the default height is too small and points are not all visible by default.
- **Cause (fifth follow-up):** the half-height default deliberately hid part of the ranking and points content by default.
- **Sixth follow-up complaint (verbatim):**
  the height is the same as before. like, i can see 3/8 players, without the points. i want to see it all at start
- **Expected (sixth follow-up):** at startup, the ranking window should show all players and points content, while retaining scaling, scrolling, and resizing.
- **Actual (sixth follow-up):** the height remains the same as before; only 3/8 players are visible and points are not visible.
- **Cause (sixth follow-up):** under investigation; the previous default-height edit did not change the effective window size.
- **Seventh follow-up complaint (verbatim):**
  how hard is it to appropriately size a window? it's like x players times x pixels, what THE FUCK am i missing? it was "correct" before, just too big und unresizeable.
- **Expected (seventh follow-up):** use the straightforward player-count/content-size calculation for the default window, make it appropriately sized rather than oversized, and keep it resizable.
- **Actual (seventh follow-up):** the implementation became a sequence of sizing-condition changes instead of the simple default-size calculation.
- **Cause (seventh follow-up):** the default was being applied while ImGui was still auto-fitting partial startup content, and the implementation accumulated temporary sizing state and diagnostics.
- **Eighth follow-up complaint (verbatim):**
  ok better, it should also be resizeable in the width, and actually make the whole window including font smaller
- **Expected (eighth follow-up):** allow horizontal resizing and reduce the overall ranking-window size, including its font.
- **Actual (eighth follow-up):** the default height improved, but width resizing and overall/font scaling still need adjustment.
- **Cause (eighth follow-up):** the ranking window used the full HUD scale and a large minimum width, preventing a smaller/readable panel and limiting horizontal resizing.
- **Ninth follow-up complaint (verbatim):**
  it should be stuck on top right by default, and at least have the width to fit the players names. if total scaling is not possible.
- **Expected (ninth follow-up):** place the ranking window in the top-right corner by default and ensure its default width fits player names; keep total scaling optional if it cannot satisfy both requirements.
- **Actual (ninth follow-up):** the default position was top-left and the default width only considered rows already spawned.
- **Cause (ninth follow-up):** `SetNextWindowPos()` used the viewport's left edge, and `nameColW` only included `rows[i]` entries.
- **Tenth follow-up complaint (verbatim):**
  sorry, top left
- **Expected (tenth follow-up):** use the top-left corner for the ranking window's default position.
- **Actual (tenth follow-up):** the previous change placed it at the top-right.
- **Cause (tenth follow-up):** the previous follow-up was interpreted incorrectly; the top-right anchor must be reverted.
- **Attempts:**
  1. Read only the ranking window, its visibility API, and related scoring/close helpers. Confirmed the forced sizing and missing controls; no code changed yet.
  2. Designed a minimal overlay-only change: reduce the normal ranking HUD scale, set initial position/size only on first use, retain ImGui saved window settings, pass the visibility flag for the native title-bar close button, and use Start+B as the controller toggle. **Result:** implementation pending; final-score close behavior is separate and will not be changed.
  3. Applied that change in `NetOverlay.cpp`, then corrected the combo to a bitwise Start+B test, allowed scrolling when resized, and made row widths follow the actual window width. **Result:** first implementation applied; build and visual verification pending.
  4. Follow-up received from owner testing. No code changed for this follow-up yet.
  5. Restored full `WindowScale()`, capped ranking-row display names to 12 characters, and disabled saved window settings so the previous reduced-scale tiny size is not restored. Mouse resizing remains available for the current session. **Result:** follow-up implementation applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  6. Second follow-up received from owner testing. No code changed for this follow-up yet.
  7. Changed the default ranking size to use `kMaxPlayers` rows, including CPU karts, reapplied size/position on window appearance, enlarged the minimum size, and reduced the display-name cap from 12 to 10 characters. Mouse resizing remains available. **Result:** second follow-up implementation applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  8. Third follow-up received from owner testing with a screenshot. No code changed for this follow-up yet.
  9. Halved the default ranking-window height while preserving the 10-character display-name cap and mouse resizing. **Result:** third follow-up implementation applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  10. Fourth follow-up received from owner testing with another screenshot. No code changed for this follow-up yet.
  11. Switched approaches: use the actual content height for a half-size default, halve the minimum width/height constraints, and apply the default once per race with `ImGuiCond_Always` so auto-fit cannot keep restoring the large window. Manual resize remains available after the initial default. **Result:** root-cause correction applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  12. Fifth follow-up received from owner testing. No code changed for this follow-up yet.
  13. Increased the default ranking height to the full calculated content height so all kart and championship points rows are visible, while preserving scaling, scrolling, and resizing. **Result:** fifth follow-up implementation applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  14. Sixth follow-up received from owner testing. No code changed for this follow-up yet.
  15. Added change-only diagnostics for the requested ranking height and the final ImGui window size. The first diagnostic build completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; the final-size log was then added. **Result:** diagnostic build pending.
  16. Repeated default-height and minimum-size changes did not resolve the owner’s report. The next step is blocked pending the requested/final-size log output; no further blind sizing changes will be made. **Result:** loop guard triggered.
  17. Captured the runtime log myself. It showed the new diagnostics but every value was the literal text `{}` because `LUSLOG_DEBUG` uses printf-style formatting. Corrected the new log format strings to `%u`/`%d` so the next capture will contain actual requested and final sizes. **Result:** diagnostic format corrected; rebuild and recapture pending.
  18. Captured the corrected runtime log: `contentH=178`, `defaultH=320`, `minH=320`, and `finalH=320`. The minimum-height constraint was forcing the window larger than its content. Removed the minimum-height clamp and changed startup sizing to wait until all eight kart rows and all championship points rows exist, then use the full content height once per race. Manual resizing remains available afterward. **Result:** startup timing corrected; rebuild and visual verification pending.
  19. The next runtime capture showed the requested height changing during startup while the final height remained small, confirming that the one-time `ImGuiCond_Always` size was being applied while rows were still arriving. Changed startup sizing to `ImGuiCond_FirstUseEver` so the window is sized once and later manual resizing is not overridden. **Result:** condition corrected; rebuild and runtime verification pending.
- **Attempts (continued):**
  20. Simplified the implementation: removed the temporary per-race sizing state and diagnostics, calculate the default from all eight kart rows plus all points rows, and apply it on window appearance with `ImGuiCond_Appearing`. Positive requested sizes prevent ImGui auto-fit from overriding later manual resizing. **Result:** simplified implementation applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. A fresh game launch completed; the temporary diagnostics were removed, so no new numeric size log was produced. Visual confirmation of the final default remains pending.
- **Attempts (continued):**
  21. Applied an eighth-follow-up change scoped to the ranking window: reduced its HUD/font scale to 75%, lowered the minimum width, and retained mouse resizing in both dimensions. **Result:** implementation applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  22. Ninth follow-up: anchored the initial window position at the viewport's top-right using an `(1, 0)` pivot, and included every occupied roster name (capped at the existing 10-character display limit) in the default width calculation. **Result:** implementation applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  23. Tenth follow-up correction: restored the default position to the viewport's top-left while preserving the roster-name width calculation and manual resizing. **Result:** correction applied; `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
- **Fix:** Top-left default position and default width based on all roster names, with manual resizing preserved.
- **Status:** fixed in code, build checked; visual verification pending (tenth follow-up)

### 3. Player-name scaling (build checked; visual verification pending)
- **Complaint (verbatim):**
  3. the player names are way too big ofter the karts names if you are close, it should scale with the distance.
- **Cause:** `AText::Draw()` computes camera-to-name distance for culling/fading, but `AText::DrawText3D()` always applies the actor's unscaled world-space `Scale` (1.0 for network name tags). The tag therefore grows in screen space as the kart gets close instead of scaling with distance.
- **Attempts:**
  1. Traced `NetPuppet.cpp` name-tag spawning into `AText::Draw()` and `DrawText3D()`, plus the existing distance helper. No code changed yet.
  2. Found that the PC distance helper returns scaled squared horizontal distance, not camera distance. Added actual 3D camera-to-tag distance scaling for `FOLLOW_PLAYER` text in `AText::DrawText3D()`, clamped to 0.25x through 4x and using the existing matrix helpers. **Result:** first implementation applied; build and visual verification pending.
- **Fix:** Scale follower name tags by actual camera distance with bounded world-space scale; stationary text is unchanged.
- **Status:** fixed in code, build checked; visual verification pending. `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

### 4. Finish-line timer after all humans finish (build checked; runtime verification pending)
- **Complaint (verbatim):**
  4. if all (human) players in a normal versus/gp multiplayers crossed the finish screen, it still waits the "finish line timer" for no reason
- **Cause:** In the Grand Prix path, `NetPuppet::TickGrandPrix()` always calls `HostBeginGpClose()` after the first finisher and `NetSession::Tick()` only finishes when that deadline expires. There is no all-human-finished check. The current source has no corresponding closing timer for a plain net Versus race (`mGpActive == false`), so the reported timer wait is in the GP path; plain Versus has a separate ending issue to keep separate if confirmed.
- **Attempts:**
  1. Traced the GP finish recording, closing timer, result provider, and normal-versus start path. No code changed yet.
  2. First fix design: in `NetPuppet::TickGrandPrix()`, after recording a finisher, check whether every human slot in the frozen `StartMask()` has its player ID in `mFinishSeen`; if so call `HostFinishGpRace()` immediately. CPU-only rows still use the normal closing timer. **Result:** design recorded; implementation pending.
  3. Implemented that all-human check after finish recording, using `PlayerIdForSlot()` and a debug log. **Result:** first implementation applied; build and runtime verification pending.
  4. Final review found the check still tested `net.Slot(slot).used`, making the condition depend on the live lobby despite using the frozen start mask. Removed that live-roster test so only slots occupied at race start are required to finish. **Result:** root-cause correction applied; rebuild required.
- **Fix:** Skip the GP closing wait once every participating human in the frozen start mask has crossed; CPU-only karts still use the timer.
- **Status:** fixed in code, build checked; runtime verification pending. Final `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED` after the frozen-start-mask correction. Plain standalone Versus ending remains a separate unverified path.

### 5. Human replacement by CPU (build checked; runtime verification pending)
- **Complaint (verbatim):**
  5. if a human player leaves the game, in the next track, he won't get replaced by a CPU
- **Cause:** Likely the host's frozen/configured CPU filler count is not increased when a human slot becomes vacant. `NetplaySkipGridIndex()` fills only free rows covered by `RaceCpuCount()`; with eight humans and zero configured fillers, a departed row remains inactive on the next track.
- **Attempts:**
  1. Traced next-track spawn, start-mask freezing, and peer disconnect handling. No code changed yet.
  2. First fix design: when the host releases a human slot, increase `mCpuCount` by one (capped at free rows), and apply the same change in both disconnect and Bye handling. `ArmRaceHost()` will then broadcast the larger count for the next track. **Result:** design recorded; implementation pending.
  3. Added `NetSession::ReleaseOccupiedSlot()` and called it from both release paths. It clears the slot, increments the host CPU filler count within the free-row cap, logs, and broadcasts the roster. **Result:** first implementation applied; build and runtime verification pending.
- **Fix:** Replace a departed human with an AI filler on the next race through shared host slot-release handling.
- **Status:** fixed in code, build checked; runtime verification pending. `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

### 6. Final score screen scrolling (build checked; visual verification pending)
- **Complaint (verbatim):**
  6. the final score screen with the results should scroll automatically, or be scrollable at least with mouse, if there are like 8 maps with 8 players, it can be bigger than a screen.
- **Cause:** `DrawGrandPrixFinale()` computes full content height but draws directly to the foreground draw list without screen-height clamping, mouse-wheel offset, or clipping. Long recaps extend beyond the viewport.
- **Attempts:**
  1. Traced the final-results layout and confirmed there is no scroll state or clipping. No code changed yet.
  2. Added a bounded mouse-wheel offset, viewport clipping, and a fixed close/hint area. The first draw used a row-loop color variable outside its scope and put the hint inside the scroll region; corrected the height calculation and moved the hint outside the clipping region with its own color. **Result:** second correction applied; build and visual verification pending.
  3. Reserved separate header and hint rows and corrected full-height/layout calculations for short recaps. Final `build_check.bat` completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
- **Fix:** Mouse-wheel scrolling with clipped results content and fixed close/header/hint controls.
- **Status:** fixed in code, build checked; visual verification pending

### 7. Red shell behaviour (source verified; runtime verification pending)
- **Complaint (verbatim):**
  7. red shell seems going rogue with 8 players, can you just verify this behaviour? it seems to never hit, especially at "toad's turnpike"
- **Cause:** No eight-player-specific defect confirmed in the reviewed path. Collision iteration uses `NUM_PLAYERS`, not four. `ShellActor.playerId` at offset `0x14` aliases `Actor.rot[2]`, so collision owner identity is populated. Rank lookup and lock-on movement are present. Toad’s Turnpike vehicles do not enter the red-shell/player collision switch.
- **Attempts:**
  1. Traced shell spawn, release, target selection, steering, and player/actor collision filtering. No code changed.
  2. Checked collision iteration and Toad’s Turnpike vehicle update/interactions. Confirmed eight-player collision coverage; vehicles are not in the red-shell/player collision switch.
  3. Checked actor layouts and owner initialization. Confirmed `ShellActor.playerId` aliases `Actor.rot[2]` intentionally; no owner-field mismatch.
- **Fix:** No speculative gameplay change. Source behavior is consistent with eight-player target/collision handling; the reported Toad’s Turnpike misses still require an eight-player runtime check because this review cannot confirm actual hits.
- **Status:** source verified; runtime verification pending

## Tasks
- [x] 1. Investigate and fix bug 0, run `build_check.bat`, and update this plan.
- [x] 2. Investigate and fix bug 1, run `build_check.bat`, and update this plan.
- [x] 3. Investigate and fix bug 2, run `build_check.bat`, and update this plan.
- [x] 4. Investigate and fix bug 3, run `build_check.bat`, and update this plan.
- [x] 5. Investigate and fix bug 4, run `build_check.bat`, and update this plan.
- [x] 6. Investigate and fix bug 5, run `build_check.bat`, and update this plan.
- [x] 7. Investigate and fix bug 6, run `build_check.bat`, and update this plan.
- [x] 8. Investigate and verify bug 7, run `build_check.bat`, and update this plan.
- [x] 9. Final review, final build, and changed-file report.

## Next step
Obtain the ranking size diagnostic log (`[NetOverlay] ranking size ...` and `[NetOverlay] ranking final size ...`) from the owner’s next retest, then fix the actual constraint. No automatic commit was made.

## Changed files
- `include/common_structs.h`: per-player thunder countdown state.
- `include/defines.h`: shared thunder countdown duration.
- `src/engine/actors/Text.cpp`: distance-scaled follower name tags.
- `src/engine/network/NetPuppet.cpp`: delayed replicated thunder and all-human GP finish check.
- `src/engine/network/NetSession.cpp`: shared departed-human CPU fill handling.
- `src/engine/network/NetSession.h`: shared slot-release declaration.
- `src/engine/registry/RegisterItemTables.cpp`: thunderbolt limited to back-of-field ranks in the eight-rank human table.
- `src/port/ui/Menu.cpp`: restore font scale before popping menu fonts.
- `src/port/ui/NetOverlay.cpp`: ranking window controls/size, thunder warning, final-results scrolling.
- `src/racing/actors_extended.c`: delayed local thunder and owner-only strike release.
- `src/spawn_players.c`: clear thunder countdown on spawn.
- `plans/bugfix-8-player-testing.md`: canonical report and investigation record.
- `plans/bugfix-netcode-rubber-banding.md`: pre-existing untracked file; not modified by this task.

## Open questions / blockers
- Bug 2: the requested and final ranking-window sizes are needed to identify why the height remains unchanged. The diagnostic build/self-checks passed, but no runtime log output has been supplied yet.
- Eight-human runtime verification remains for the gameplay and UI changes; the final build/self-checks do not replace that test.
- Bug 4: the Grand Prix early-finish path is implemented. The standalone normal-Versus ending path was not changed and remains unverified.
- Bug 7: source review found no eight-player-specific defect, but actual Toad’s Turnpike hit behavior still needs runtime confirmation.
