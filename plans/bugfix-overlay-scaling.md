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
