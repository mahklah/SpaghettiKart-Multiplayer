# Plan: Track previews in the host overlay

## Goal
Show existing course previews beside tracks in the host Grand Prix selector, using minimap or text fallbacks where needed. Provide an image-and-name multi-select tile picker, preserve the host's selected-track ordering, and keep the multiplayer overlay full-screen with vertical scrolling. Implementation is recorded as complete; current in-game visual and runtime verification remains pending.

## Decisions
- Reuse the original 128x78 course preview textures for built-in track IDs 0–19 through the declared 20-entry preview table; do not create a screenshot-generation pipeline or change registry IDs.
- Custom tracks use their existing `minimap.png` through archive-aware loading. If no original preview or minimap is available, show the track name without an image rather than failing asset loading.
- Previews appear in both the selected Grand Prix list and picker choices. Reuse [`LoadTrackPreview()`](../src/port/ui/MultiplayerWindow.cpp:74) and `sGpTracks`; do not add another selection store or dependency.
- Tiles toggle tracks with whole-tile clicking and a clearly visible selected border. Duplicate insertion is ignored, new selections append to the host's list, and the maximum-track limit is enforced without making deselection impossible: at the limit the picker stays available and only unselected tiles are disabled.
- The tile picker remains alphabetized for browsing, while the selected Grand Prix list preserves selection order. This alphabetical-picker discrepancy remains visible for owner review rather than being silently re-sorted.
- Selected-list order survives save/load and is used when starting Grand Prix. Up/Down controls move existing rows and save after each move; removal controls remain available.
- Keep layout changes multiplayer-only. Use the full viewport and one vertical scroll area with visible labels; other settings pages retain their existing layout. Scale preview images to the available width.

## Key findings
- [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:531) owns the host-only Grand Prix list and picker. [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:177) saves every slot and clears unused slots; [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:205) loads the saved list.
- [`Menu.cpp`](../src/port/ui/Menu.cpp:731) previously gave single-column sections an oversized child with auto-resize, while the multiplayer page nested another child and could exceed the viewport. The final implementation uses the viewport for the multiplayer page and one vertical scroll area.
- [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:544) previously used unscaled image widths and unwrapped labels, allowing horizontal overflow. The final rows keep previews and labels within the row width.
- [`textures.c`](../src/data/textures.c:1564) contains original 128x78 previews for all 20 built-in tracks; [`menu_items.c`](../src/menu_items.c:803) collects their preview symbols.
- [`Registry.h`](../src/engine/registry/Registry.h:9) has no preview field. Custom-track minimaps are raw packed pixel data in the registry, so [`TrackBrowser.cpp`](../src/engine/TrackBrowser.cpp:18) supplies the track directory through `TrackInfo::Path` and loads `Path + "/minimap.png"` from the associated archive instead.
- [`Fast3dGui.cpp`](../libultraship/src/fast/Fast3dGui.cpp:756) dereferences a resource-load result without a null check. The picker must load and validate resources before texture upload; no change to that library file is part of this documentation task.
- [`SceneManager.cpp`](../src/engine/editor/SceneManager.cpp:194) confirms that custom minimaps are loaded from `minimap.png`, so tracks without an image remain text-only.
- [`NetSession.cpp`](../src/engine/network/NetSession.cpp:1465) copies the host's existing vector order, and [`NetProtocol.h`](../src/engine/network/NetProtocol.h:755) preserves that order in the Grand Prix start payload.

## Completed work
- [x] Reused the original preview table for the 20 built-in tracks without changing registry IDs.
- [x] Added null-safe built-in preview loading, archive-aware custom minimap loading, and text-only fallback.
- [x] Added scaled, labeled previews to the selected list and picker; implemented the full-tile multi-select grid with preview above the track name.
- [x] Preserved duplicate prevention, saving, maximum-track enforcement, and deselection at the limit.
- [x] Added a visible border around every selected tile.
- [x] Removed alphabetical sorting from selected-list load/insertion, appended new selections, and added Up/Down reordering with save after each move.
- [x] Made the multiplayer overlay full-viewport with vertical scrolling and visible track names; other settings pages were left unchanged.
- [x] Historical [`build_check.bat`](../build_check.bat) runs recorded `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`. These are implementation-history results, not current runtime verification.

## Canonical requests
- Selected border (verbatim): "this is great, but can you show somehow (maybe with a border) which map has already been selected?"
- Selection order (verbatim): "if i add tracks as host, i should be in the order i select them. they should also be moveable in the list after selecting them"
- Layout (verbatim): "well this looks awful., i can see some selection bars but not what it is for.  at least at a horizontal scrolling wheel to the menu if it is that wide.
BUT EVEN BETTER would be, if the overlay menu would scale with the the screen and actually be full screen. (not just a small window)"

## Next step
In-game visual and runtime verification remains pending for built-in and custom images, text-only fallback, tile clicking and selected borders, duplicate prevention, reordering and save/load order, the maximum-track limit, deselection at the limit, full track names, image scaling, and full-viewport fit with one vertical scroll area. Also confirm the intentional/current alphabetical picker ordering versus selection-ordered selected list matches owner expectations.

No build or runtime check was run for this documentation-only compaction. Changes remain uncommitted; unrelated pre-existing changes, including `libultraship`, must be preserved.

## Open questions / blockers
- Confirm whether the alphabetized picker is acceptable or whether browsing should follow selected-list order; do not change final behavior as part of this compaction.
- The return/selection behavior and layout still require owner review in the running game.
