# Bugfix: Windows package layout and character icons

## Bugs

### Nested ZIP in Windows package (2026-12-23): fixed in source, CI verification pending
- **Complaint (verbatim):** "why was there a zip in the zip?"
- **Expected vs actual:** **Expected:** one clear top-level archive with no redundant nested ZIP. **Actual:** the owner encountered a ZIP inside a ZIP after downloading it.
- **Cause:** [`.github/workflows/main.yml`](.github/workflows/main.yml:43) created `spaghetti-windows-x64.zip`, and `upload-artifact` uploaded that ZIP file; Actions created its own artifact ZIP around it.
- **Attempts:**
  1. Recorded the complaint before code search, grep, file reading, or builds.
  2. Identified the double archive in the Windows packaging workflow.
  3. Changed the artifact upload to use the package folder directly; validated the workflow YAML, packaging-layout assertion, `build_check.bat`, and `git diff --check`.
- **Fix:** Updated [`.github/workflows/main.yml`](.github/workflows/main.yml:35) to upload `spaghetti-Release/` directly. The tag-release step creates the release ZIP inside CI only when needed. The change is uncommitted and unpushed; the corrected CI artifact layout still needs verification.

### Multiplayer lobby character tiles lacked icons (2026-12-23): open
- **Complaint (verbatim):** "character selection lacked icons"
- **Owner clarification:** "The multiplayer lobby character tiles; the original character-selection screen was fine."
- **Expected vs actual:** **Expected:** multiplayer lobby character tiles display portraits. **Actual:** map selection was good, but the multiplayer lobby character tiles lacked icons; the original character-selection screen was fine.
- **Cause:** The multiplayer tile loader passes CI8 portrait data to the GUI texture loader. The upstream CI `libultraship` commit rejects `Palette8bpp` in its raw path and has no `Palette8bpp` switch case, while your local submodule edit adds that case. The original character-select screen uses a separate, working texture path.
- **Attempts:**
  1. Recorded the complaint before code search, grep, file reading, or builds.
  2. Traced [`player_select_menu_act()`](src/menus.c:1564) to [`animate_character_select_menu()`](src/menu_items.c:4131) and [`D_800E7D54`](src/menu_items.c:799). The original screen uses this separate path and is confirmed working by the owner.
  3. Inspected the local archives: `spaghetti.o2r` has 369 entries and no character-face/name matches; `mk64.o2r` has 32,447 entries and 171 character-texture matches, including portrait/TLUT entries.
  4. Traced [`GameEngine::GenAssetFile()`](src/port/Engine.cpp:279) and [`GameExtractor::GenerateOTR()`](src/port/GameExtractor.cpp:188) to confirm that ROM extraction is the supported user-side path.
  5. Compared the CI submodule commit `60c9bb7` and local `libultraship` edit: the upstream loader rejects `Palette8bpp` in its raw path and has no `Palette8bpp` switch case, while the local edit adds that case.
  6. Added [`CharacterPreview::DecodeCi8Rgba()`](src/port/ui/CharacterPreview.h:15) and used it only in [`LoadCharacterPreview()`](src/port/ui/MultiplayerWindow.cpp:175) to convert CI8 portraits to RGBA32 before the existing GUI upload. Added synthetic conversion/validation coverage in [`TestCharacterPreview()`](tests/net_selfcheck.cpp:1401).
  7. Ran `build_check.bat`: Windows build, all existing self-checks, the new `character preview CI8 decode ok` check, and TCP checks passed with `BUILD+SELFCHECK OK`.
- **Fix:** Implemented in `src/port/ui/MultiplayerWindow.cpp` and `src/port/ui/CharacterPreview.h`; no submodule changes were made. Build and self-checks pass, but visual verification of the lobby tiles is still pending.

## Next step

Run the multiplayer lobby in the Windows build and confirm that the character tiles show portraits. Keep the packaging-only correction separate.

## Open questions / blockers

- Visual verification of the lobby tiles remains pending; the automated check verifies CI8 decoding, not rendering.
