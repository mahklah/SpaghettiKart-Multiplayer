# Plan: FPS cap and game tick rate

## Goal
Honor the selected graphics FPS setting during gameplay and netplay, make 60 fps the minimum selectable/default setting, support higher rates through interpolation, and preserve the engine's normal 60 logic steps per second at nominal cadence.

## Canonical complaints

### FPS setting and gameplay cap (2026-12-22): implemented; in-game verification pending
- **Complaint 1 (verbatim):** "i thought we fixed that 60 fps somewhere. it should be minimum setting and allow more with interpolation."
- **Complaint 2 (verbatim):** "i thought we increased the "tick rate" with that. also if i increase the fps and then can see that in the menu but as soon as i start the game it seems to capped to 30"
- **Owner clarification:** the cap occurs during a netplay race on both host and client. FRAPS also showed 30 fps in the race, while the graphics-menu value matched the selected rate in the menus.
- **Expected:** the selected FPS setting remains in effect when gameplay starts; 60 fps is the minimum setting and higher rates are available through interpolation.
- **Actual:** netplay presentation dropped to 30 fps on both machines.

## Final decisions
- Remove the netplay renderer FPS override and the incorrect 30 fps fallback instead of trying to measure presented FPS from outer-loop iterations.
- Keep the engine's normal two logic ticks per nominal 30 Hz outer-loop iteration and restore the player's saved game-speed setting when the race ends.
- Set the normal graphics slider minimum/default and runtime minimum to 60 fps; higher values remain available through interpolation. Vsync can still clamp the effective target to the display refresh rate.
- Keep the developer-only interpolation-target override inert during a live net race.
- Do not add a global fixed-timestep accumulator in this bugfix. Nominal cadence is not a guarantee under renderer overload or after a stalled frame; that is a separate, larger change.

## Fix
- Removed the netplay renderer FPS override, fallback watchdog, and temporary diagnostics in [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp), [`NetPuppet.h`](../src/engine/network/NetPuppet.h), [`Engine.cpp`](../src/port/Engine.cpp), and [`Engine.h`](../src/port/Engine.h).
- Netplay preserves the normal two-tick logic cadence and restores the saved game-speed value on race over, Battle result, or reset in [`NetPuppet::Tick()`](../src/engine/network/NetPuppet.cpp:1121) and [`NetPuppet::Reset()`](../src/engine/network/NetPuppet.cpp:4146).
- The graphics slider starts at 60 fps in [`PortMenu.cpp`](../src/port/ui/PortMenu.cpp:271), with saved-value clamping in [`UIWidgets.cpp`](../src/port/ui/UIWidgets.cpp:350).
- The pacing invariant is covered in [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp:1391), and the design note is in [`multiplayer-plan.md`](multiplayer-plan.md:14).

## Verification status
- **Historical implementation checks:** the final [`build_check.bat`](../build_check.bat) run passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; [`git diff --check`](.gitignore) reported no whitespace errors, and no references to the removed netplay FPS override, fallback state, or temporary diagnostics remained in [`src`](../src).
- **Current documentation-only compaction:** no build or runtime verification was run. These historical green results are not current runtime verification.
- **Pending runtime verification:** in-game FRAPS verification at 60 fps and at a higher interpolated target remains pending on both machines.

## Next step
Verify a netplay race at 60 fps and at a higher interpolated target with FRAPS on both machines.

## Open questions / blockers
- No fixed-timestep accumulator was added. A machine that cannot sustain the selected renderer target can still slow simulation; a wall-clock accumulator is a separate upgrade.
