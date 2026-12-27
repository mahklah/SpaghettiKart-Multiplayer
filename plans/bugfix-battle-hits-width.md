# Plan: Battle-mode hits column width

## Goal
Make the battle-mode live menu wide enough by default to show the Hits column, including when hosting. Done when the Hits column is visible by default and the build/self-checks pass.

## Decisions
- Investigate only this complaint first.
- Use the smallest width/layout correction that fixes the shared battle live-board path.
- Do not commit automatically.

## Bugs

### Name length in battle rows (build checked; visual verification pending)
- **Complaint (verbatim):**
  the problem is the length of the name. limit to 10, and scale it accordingly
- **Expected:** battle-mode player names are capped at 10 characters, and the name column is scaled from that capped text.
- **Actual:** battle rows retain the full roster name, and the name column can become wider than intended.
- **Cause:** `DrawBattleLiveBox()` copies the full roster name and measures `rows[i].name` directly. Only the additional roster-width loop applies a 10-character display cap.
- **Attempts:**
  1. Inspected `DrawBattleLiveBox()`: `sBattlePart.name[pid]` used `strncpy(..., kMaxNameLen - 1)`, preserving names up to the protocol buffer limit; `nameColW` measured that full string. **Result:** cause confirmed; no code changed yet.
  2. Changed battle row name capture to `snprintf(..., "%.10s", nm)`, so both the displayed row and its measured name use the 10-character text. **Result:** first name-length correction applied; build and visual verification pending.
- **Fix:** Cap battle row player names at 10 characters and measure the name column from that capped text.
- **Status:** fixed in code, build checked; visual verification pending. [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED` after the 10-character cap.

### Battle-mode Hits column missing by default (build checked; visual verification pending)
- **Complaint (verbatim):**
  the width scaling of the menu in battle mode does not seem to cover the "hits" by default. as host it looks like it is missing.
- **Expected:** the battle-mode menu’s default width includes the complete Hits column, including when hosting.
- **Actual:** the Hits column appears to be missing or cut off by default when hosting.
- **Cause:** the default panel width was calculated from `contentW` plus padding, while the Hits column is positioned after the name column and also needs its own width and right padding. The separate header width calculation could also choose a narrower default.
- **Follow-up complaint (verbatim):**
  the width of the host ranking window in the battle mode is too narrow, still no hits seen by default
- **Expected:** the host’s battle-mode ranking window is wide enough by default to show the Hits column.
- **Actual:** the host’s battle-mode ranking window remains too narrow and Hits are still not visible by default.
- **Cause (follow-up):** the default width calculation includes the Hits column, but a vertical scrollbar reduces the usable content width. The runtime log showed `content=483`, `panel=523`, `default=523`, `region=483`, `scrollMaxY=0` initially, then `region=466`, `scrollMaxY=37` and smaller regions afterward. The Hits column needs 483 pixels, so the scrollbar clips it even though the requested window width is sufficient.
- **Attempts:**
  1. Inspected `DrawBattleLiveBox()` only: `contentW` includes `hitsColW`, but `hitsX = nameX + nameColW + colGap`; the default width must account for that column and the right edge. No code changed yet.
  2. Checked ImGui’s size-constraint path; the viewport maximum can clamp the default width on small screens, but the layout calculation itself also needs the Hits column’s right edge. No code changed yet.
  3. Split the battle panel width into content/championship width and header width, then use their maximum as the default width while preserving resizing. **Result:** first width correction applied; build and visual verification pending.
  4. Added and ran change-only diagnostics. The runtime log showed `content=483`, `panel=523`, `default=523`, `viewport=3840`, `name=102`, `hits=68`, and `final window=523`. This rules out a smaller requested window; the next check was whether a vertical scrollbar reduces the content region and clips Hits. **Result:** diagnostic captured; scrollbar clipping confirmed.
  5. Added content-region and scroll measurements. The log showed `region=483` with `scrollMaxY=0`, then `region=466` with `scrollMaxY=37`, and later smaller regions as the scrollbar appeared. **Result:** root cause confirmed: the default width did not reserve scrollbar space, so the Hits column was clipped when the vertical scrollbar appeared.
- **Fix:** Include the Hits column’s full extent, right padding, and scrollbar allowance in the battle window’s default width calculation. Removed the temporary diagnostics after capturing the root cause.
- **Status:** fixed in code, build checked; visual verification pending. [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED` after the scrollbar correction.

## Tasks
- [x] 1. Inspect only the battle live-board width and Hits-column layout (files: [`src/port/ui/NetOverlay.cpp`](src/port/ui/NetOverlay.cpp)).
- [x] 2. Apply the minimal default-width correction and run [`build_check.bat`](build_check.bat).
- [x] 3. Cap battle row player names at 10 characters and run [`build_check.bat`](build_check.bat).

## Next step
Build and visually verify the 10-character battle-name cap and the Hits column. No automatic commit was made.

## Verification record
- Initial runtime diagnostics showed `content=483`, `panel=523`, and `final window=523`.
- Content-region diagnostics showed the scrollbar reducing the usable region to `466` and smaller values, with `scrollMaxY=37` and above.
- The fix reserves `ImGuiStyleVar_ScrollbarSize` when championship content can require a vertical scrollbar.
- [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED` after the correction.

## Open questions / blockers
- None at intake.
