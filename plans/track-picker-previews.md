# Plan: Track previews in the host overlay

## Goal

Show the original course preview image beside each track in the host Grand Prix selector, using the existing assets and minimap fallback where no original preview exists.

## Decisions

- Reuse the original 128x78 course preview textures already present in the game data; do not create a screenshot-generation pipeline.
- Reuse the original preview table through its declared 20-entry array; built-in track IDs 0-19 map to those entries and custom tracks use `minimap.png` instead.
- Show previews in the existing host Grand Prix list and Add track combo so selection and ordering stay unchanged.
- Use each built-in track's existing preview resource through the same GUI texture loader already used by the result overlay.
- Custom tracks without an original preview use their existing minimap texture; if no minimap is available, show the track name without an image rather than failing asset loading.

## Key findings

- [`Menu.cpp`](src/port/ui/Menu.cpp:555) sizes the shared menu container, while [`Menu.cpp`](src/port/ui/Menu.cpp:731) gives single-column sections a child height of `windowHeight * 4` with auto-resize. This allows long multiplayer content to expand beyond the viewport.
- [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:277) draws all multiplayer controls in that child and pushes a fixed 250-pixel item width. [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:544) draws preview rows with unscaled image widths and unwrapped labels, so long track names can force horizontal overflow.
- [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:531) owns the host-only Grand Prix list and Add track combo. Previews are implemented locally to avoid changing registry IDs.
- [`textures.c`](src/data/textures.c:1564) contains original 128x78 preview textures for all 20 built-in tracks, including Block Fort, Skyscraper, Double Deck, and Big Donut. The preview symbols are collected in [`menu_items.c`](src/menu_items.c:803).
- [`NetOverlay.cpp`](src/port/ui/NetOverlay.cpp:638) already demonstrates loading an existing texture resource into an ImGui texture through Fast3dGui. This is the reusable loading pattern for the host picker.
- [`Registry.h`](src/engine/registry/Registry.h:9) has no preview field. Built-in minimap symbols are resource paths, but custom-track `MinimapTexture` is raw packed pixel data and must not be passed to the GUI resource loader.
- [`TrackBrowser.cpp`](src/engine/TrackBrowser.cpp:18) stores the custom track directory in `TrackInfo::Path`; its image is available as `Path + "/minimap.png"` and can be loaded through the archive associated with that file.
- [`Fast3dGui.cpp`](libultraship/src/fast/Fast3dGui.cpp:756) dereferences the result of `LoadResource` without a null check. The picker must load and validate resources before calling texture upload helpers.
- [`SceneManager.cpp`](src/engine/editor/SceneManager.cpp:194) confirms that custom minimaps are loaded from `minimap.png`; tracks without an image must remain text-only rather than failing.

## Tasks

- [x] 1. Reuse the original preview table for the 20 built-in tracks, without changing registry IDs (files: [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp), [`menu_items.h`](src/menu_items.h)).
- [x] 2. Add null-safe GUI texture loading for built-in previews and archive-aware `minimap.png` loading for custom tracks, with a text-only fallback (files: [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp)).
- **Attempt 1:** `LoadResource` returned `Ship::IResource`, but `LoadGuiTexture` requires `Fast::Texture` > build failed with C2665. Cast the built-in resource to `Fast::Texture` and rebuild. Custom minimap loading must remain archive-aware and null-safe.
- **Attempt 2:** Reused the original preview table through an incomplete extern array declaration > editor reported an incomplete-type error. Declared the known 20-entry table; the build now passes. Registry order matches the preview table and custom tracks receive later IDs.
- [x] 3. Draw visible track labels with previews beside each Add track choice and in the selected Grand Prix list (files: [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp)).
- [x] 4. Run [`build_check.bat`](build_check.bat): `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`. In-game picker layout inspection remains pending.
- [ ] 5. Verify built-in and custom-track image loading and fallback in-game, then leave changes uncommitted for owner review.
- [x] 6. Scale preview images and keep other settings pages unchanged except the multiplayer overlay.
- **Verification:** [`build_check.bat`](build_check.bat) passes with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`. In-game verification of viewport fit, long track names, and custom image fallback remains pending.
- [x] 7. Make the multiplayer overlay full-screen with vertical scrolling and visible track names (files: [`Menu.cpp`](src/port/ui/Menu.cpp), [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp)).

## Owner feedback — layout correction (2026-12-21)

- **Complaint:** "well this looks awful., i can see some selection bars but not what it is for.  at least at a horizontal scrolling wheel to the menu if it is that wide.
- BUT EVEN BETTER would be, if the overlay menu would scale with the the screen and actually be full screen. (not just a small window)"
- **Expected:** Track choices must show their names, and the multiplayer overlay must scale to the screen, preferably full-screen, with usable scrolling instead of clipped or unlabeled rows.
- **Actual:** The custom `##track` selectable rows can render as empty selection bars, and the shared menu still caps its inner size at 1280x800.
- **Cause:** the multiplayer page added a nested child inside an already oversized settings child, and its track rows placed a full-width button after an image. The shared menu also limits its inner block to 1280x800.
- **Decision:** keep the change multiplayer-only. Use the full viewport for that page, one vertical scroll area, and visible labels on the track controls. Other settings pages retain their existing layout.

## Layout bug — overlay and track rows (2026-12-21): implemented, in-game verification pending

- **Complaint (verbatim):** "well this looks awful., i can see some selection bars but not what it is for.  at least at a horizontal scrolling wheel to the menu if it is that wide.
BUT EVEN BETTER would be, if the overlay menu would scale with the the screen and actually be full screen. (not just a small window)"
- **Expected:** The overlay uses the screen, track names are visible, and long content scrolls vertically without clipping.
- **Cause:** the overlay caps its inner menu at 1280x800, multiplayer adds another child inside an oversized settings child, and track rows place full-width buttons after images.
- **Fix:** use the viewport for the overlay, one scroll area, and visible labeled track controls with previews inside the row width.

## Tile map multi-selection (2026-12-21)

## Goal

Replace the single-choice Add track combo with an image-and-name tile grid where each tile toggles a track in the host Grand Prix list. Done when tiles show the existing preview above the track name, support multiple selected tracks, and preserve the saved list and maximum-track limit.

## Decisions

- Reuse [`LoadTrackPreview()`](src/port/ui/MultiplayerWindow.cpp:74) and the existing `sGpTracks` vector; do not add another selection store.
- Toggle tracks on tile clicks, ignore duplicate insertion, sort and save through the existing helpers, and stop adding when `kMaxGpTracks` is reached.
- Keep the selected Grand Prix list and removal controls unchanged.

## Key findings

- [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:597) currently draws one `Selectable` per track inside `BeginCombo("Add track", "+")`; only one track is added per click.
- [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:74) already loads and caches built-in previews and custom minimaps with text fallback.
- [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:205) loads the saved list, and [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:177) saves every slot while clearing unused slots.

## Tasks

- [x] 1. Add a tile grid in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp) with preview above the track name and toggle selection.
- [x] 2. Preserve duplicates prevention, sorting, saving, and `kMaxGpTracks` enforcement using the existing helpers.
- [x] 3. Run [`build_check.bat`](build_check.bat): `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Review 1:** the first tile used only a label button, so the image was not clickable. Changed to a full-tile button with image/name drawing.
- **Review 2:** the full-tile edit removed the label declaration and used the wrong `AddText` overload; build failed with C2065/C2665. Restored the label, used the font-aware `AddText` overload, and changed tiles to `Selectable` so selected styling and whole-tile clicking are handled by ImGui.
- **Review 3:** the picker disappeared when `kMaxGpTracks` was reached, preventing deselection. Kept the picker available and disabled only unselected tiles when full.

## Next step

Visually verify the tile grid, popup behavior, duplicate prevention, and maximum-track limit in-game. The new tile-picker changes remain uncommitted for owner review.

## Selected-map border request (2026-12-21)

- **Request (verbatim):** "this is great, but can you show somehow (maybe with a border) which map has already been selected?"
- **Expected:** Selected tiles have a clearly visible border in addition to the existing toggle behavior.
- **Status:** implemented, build passed, in-game verification pending
- **Cause:** selection state exists, but the custom tile rendering did not explicitly draw a selected border.
- **Attempts:**
  1. Added a scale-aware `AddRect` border around selected tiles in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:657) > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Fix:** selected tiles now receive a visible border around the full tile in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp).

## ~~Next step~~

Test the multiplayer page in-game: confirm the panel stays inside the viewport with one scroll area, full track names fit or wrap, previews stay within the available width, and custom minimap fallback works. Leave changes uncommitted for owner review.

## Selection order and reordering (2026-12-21)

- **Request (verbatim):** "if i add tracks as host, i should be in the order i select them. they should also be moveable in the list after selecting them"
- **Expected:**
  1. Tracks appear in the host's Grand Prix list in the order selected.
  2. The host can move selected tracks up and down in that list.
  3. The order survives save/load and is used when starting Grand Prix.
- **Actual:** [`SortGpTrackList()`](src/port/ui/MultiplayerWindow.cpp:244) sorted tracks alphabetically on load and after insertion, so selection order was lost. [`StartGrandPrix()`](src/engine/network/NetSession.cpp:1465) copies the vector in its existing order, and [`GpStartPayload`](src/engine/network/NetProtocol.h:755) preserves that order on clients.
- **Status:** implemented, build passed, in-game verification pending
- **Cause:** alphabetical sorting in the UI list helper; no move controls in the selected-track rows.
- **Attempts:**
  1. Removed load/insertion sorting and added Up/Down controls around the existing remove button in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:651) > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`. The tile picker remains alphabetized for browsing, while new selections append to the host's list.
- **Fix:** preserve positional order in save/load and append new selections; move rows with Up/Down controls and save after each move.

## Open questions / blockers

- Resolved: previews appear in both the selected Grand Prix list and Add track combo.
- Resolved: custom tracks use `minimap.png` when present; otherwise they remain text-only.
