# Plan: Battle-mode player-name and balloon overlap

## Goal
Make player names render above balloons in battle mode without changing unrelated HUD behavior. Done when the name is visible above the balloons and the build/self-checks pass.

## Decisions
- Investigate only this complaint first.
- Use the smallest drawing-order change that fixes the shared path.
- Do not commit automatically.

## Bugs

### Battle-mode name hidden behind balloons (build checked; visual verification pending)
- **Complaint (verbatim):**
  can the name be drawn above the balloons in battle mode? the name is hidden behind the balloons now
- **Expected:** player names are drawn above balloons in battle mode.
- **Actual:** names are hidden behind balloons.
- **Cause:** `CM_DrawActors()` draws `AText` name tags before `render_players()`; `render_kart_particles()` then calls `func_8006D474()`, which calls `func_8006BA94()` and draws battle balloons afterward. The name is therefore emitted before the balloon and can be occluded by it. The default `HeightOffset` is also only 8 units, while balloon placement uses larger character-dependent offsets.
- **Attempts:**
  1. Traced `NetPuppet` name-tag spawning into `AText::Draw()` and `AText::DrawText3D()`; confirmed the name is a C++ actor.
  2. Traced `render_players()` into `render_kart_particles()` and `func_8006D474()`; confirmed battle balloons are drawn by `func_8006BA94()` after the name actor pass.
  3. Checked `AText::DrawText3D()` and `render_battle_balloon()`; the name uses shared text display lists while balloons use depth-tested translucent rendering. No code changed yet.
  4. Raised follower name tags to at least 12 units above the kart in battle mode in the shared `AText::FollowPlayer()` path, so names sit above the balloon cluster without changing other modes. **Result:** first position fix applied; build and visual verification pending.
- **Fix:** Battle-only minimum name-tag height of 12 units in [`AText::FollowPlayer()`](src/engine/actors/Text.cpp:164).
- **Status:** fixed in code, build checked; visual verification pending. [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

## Tasks
- [x] 1. Locate the battle-mode name and balloon drawing order (files: [`src/port/ui/NetOverlay.cpp`](src/port/ui/NetOverlay.cpp)).
- [x] 2. Apply the minimal battle-only name-height fix and run [`build_check.bat`](build_check.bat).

## Next step
Visually verify in battle mode that player names remain visible above balloons; no automatic commit was made.

## Open questions / blockers
- None at intake.
