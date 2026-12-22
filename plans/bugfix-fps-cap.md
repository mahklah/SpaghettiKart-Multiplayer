# Plan: FPS cap and game tick rate

## Goal
Honor the selected graphics FPS setting during gameplay and netplay, make 60 fps the minimum selectable/default setting, support higher rates through interpolation, and preserve the engine's normal 60 logic steps per second at nominal cadence.

## Complaint

### FPS setting and gameplay cap (2026-12-22): implemented; in-game verification pending
- **Complaint 1 (verbatim):** "i thought we fixed that 60 fps somewhere. it should be minimum setting and allow more with interpolation."
- **Complaint 2 (verbatim):** "i thought we increased the "tick rate" with that. also if i increase the fps and then can see that in the menu but as soon as i start the game it seems to capped to 30"
- **Owner clarification:** the cap occurs during a netplay race on both host and client. FRAPS also showed 30 fps in the race, while the graphics-menu value matched the selected rate in the menus.
- **Expected:** the selected FPS setting remains in effect when gameplay starts; 60 fps is the minimum setting and higher rates are available through interpolation.
- **Actual:** netplay presentation dropped to 30 fps on both machines.

## Cause
The previous netplay pacing code treated outer game-loop iterations as presented FPS. It pinned the renderer to 60 fps with one logic tick, then its watchdog measured the approximately 30 Hz outer loop and switched to the 30 fps/two-tick fallback. That created a feedback loop which capped presentation on both machines. The simulation rate was also tied to outer-loop iterations rather than a wall-clock fixed-step accumulator.

## Decisions
- Remove the netplay renderer FPS override and the incorrect 30 fps fallback instead of trying to measure presented FPS from outer-loop iterations.
- Keep the engine's normal two logic ticks per nominal 30 Hz outer-loop iteration and restore the player's saved game-speed setting when the race ends.
- Set the normal graphics slider minimum/default and runtime minimum to 60 fps; higher values remain available through interpolation. Vsync can still clamp the effective target to the display refresh rate.
- Keep the developer-only interpolation-target override inert during a live net race.
- Do not add a global fixed-timestep accumulator in this bugfix. Nominal cadence is not a guarantee under renderer overload or after a stalled frame; that is a separate, larger change.

## Key findings
- [`PortMenu.cpp`](src/port/ui/PortMenu.cpp:271): the Current FPS slider now has a 60 fps minimum and default; higher values remain available through interpolation.
- [`Engine.cpp`](src/port/Engine.cpp:302): [`GameEngine::GetInterpolationFPS()`](src/port/Engine.cpp:302) enforces a 60 fps runtime minimum and retains the existing vsync/refresh-rate clamp.
- [`Engine.cpp`](src/port/Engine.cpp:440): [`GameEngine::ProcessGfxCommands()`](src/port/Engine.cpp:440) generates interpolated presents and keeps the test-only target override inert during a live net race.
- [`NetPuppet.cpp`](src/engine/network/NetPuppet.cpp:1112): [`NetPuppet::DisableRacePacing()`](src/engine/network/NetPuppet.cpp:1112) restores the saved game-speed setting. [`NetPuppet::Tick()`](src/engine/network/NetPuppet.cpp:1121) uses two logic ticks per nominal outer iteration without changing the renderer FPS target.
- [`NetProtocol.h`](src/engine/network/NetProtocol.h:73): nominal pacing constants preserve 60 logic steps per second at the engine's nominal outer cadence. A `ponytail:` comment records the overload ceiling and the fixed-timestep upgrade path.
- [`main.c`](src/main.c:110): [`gTickLogic`](src/main.c:110) defaults to 2, and [`race_logic_loop()`](src/main.c:700) runs that many [`process_game_tick()`](src/main.c:666) calls per outer iteration.
- [`UIWidgets.cpp`](src/port/ui/UIWidgets.cpp:350): [`SliderInt()`](src/port/ui/UIWidgets.cpp:350) clamps out-of-range values so saved settings cannot bypass the slider range; [`CVarSliderInt()`](src/port/ui/UIWidgets.cpp:413) persists the clamped value.
- [`ResolutionEditor.cpp`](src/port/ui/ResolutionEditor.cpp:539): the frame-drop warning uses the same 60 fps default/minimum.

## Attempts
1. Traced the menu CVar through [`GameEngine::GetInterpolationFPS()`](src/port/Engine.cpp:302) into renderer targeting and interpolation submission; found no solo race-start overwrite.
2. Checked renderer refresh-rate detection, vsync, and the audio/frame handshake; found no independent hard-coded 30 fps limiter.
3. Compared available history for the earlier 60 fps implementation. The historical updater was broken and was not restored.
4. Added temporary opt-in outer-loop/present diagnostics and built them successfully. The owner could not inspect the logs, so the diagnostics were removed with the final fix.
5. Owner confirmed the netplay-only reproduction on both machines and confirmed with FRAPS that the 30 fps drop was real.
6. Review found and corrected two draft regressions: the nominal cadence is not a wall-clock guarantee under overload, and the developer-only interpolation-target override must remain inert during a live net race.

## Fix
- Removed the netplay renderer FPS override, fallback watchdog, and temporary diagnostics in [`NetPuppet.cpp`](src/engine/network/NetPuppet.cpp), [`NetPuppet.h`](src/engine/network/NetPuppet.h), [`Engine.cpp`](src/port/Engine.cpp), and [`Engine.h`](src/port/Engine.h).
- Netplay now preserves the normal two-tick logic cadence and restores the saved game-speed value on race over, Battle result, or reset in [`NetPuppet::Tick()`](src/engine/network/NetPuppet.cpp:1121) and [`NetPuppet::Reset()`](src/engine/network/NetPuppet.cpp:4146).
- The graphics slider now starts at 60 fps in [`PortMenu.cpp`](src/port/ui/PortMenu.cpp:271), with saved-value clamping in [`UIWidgets.cpp`](src/port/ui/UIWidgets.cpp:350).
- Updated the pacing invariant in [`net_selfcheck.cpp`](tests/net_selfcheck.cpp:1391) and the design note in [`multiplayer-plan.md`](plans/multiplayer-plan.md:14).

## Tasks
- [x] 1. Record the complaint and trace the Current FPS slider into the engine.
- [x] 2. Trace the gameplay/logic tick rate and interpolation behavior in the main loop.
- [x] 3. Add and build temporary opt-in diagnostics, then remove them with the final fix.
- [x] 4. Confirm the watchdog/renderer-override diagnosis with the owner.
- [x] 5. Remove the netplay FPS fallback/override and preserve the normal two-tick cadence.
- [x] 6. Enforce the 60 fps slider/runtime minimum and clamp saved values.
- [x] 7. Run [`build_check.bat`](build_check.bat) and update this plan.

## Verification
- Final [`build_check.bat`](build_check.bat) passed: `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
- [`git diff --check`](.gitignore) reported no whitespace errors.
- No references to the removed netplay FPS override, fallback state, or temporary FPS diagnostics remain in [`src`](src).
- In-game FRAPS verification at 60 fps and at a higher interpolated target remains pending.

## Next step
Verify a netplay race at 60 fps and at a higher interpolated target with FRAPS on both machines.

## Open questions / blockers
- No fixed-timestep accumulator was added. A machine that cannot sustain the selected renderer target can still slow simulation; a wall-clock accumulator is a separate upgrade.
