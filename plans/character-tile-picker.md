# Plan: Character tile picker

## Goal

Replace the lobby character combo with an image-and-name tile grid, including a visible selected border and existing “taken” behavior. The selector must remain single-choice and use the current lobby character update and persistence flow.

## Decisions

- Reuse the existing character IDs, names, [`NetSession.SetCharacter()`](src/engine/network/NetSession.h:1), and saved character setting; no protocol or networking changes.
- Reuse existing character artwork where possible. Do not create a new asset-generation pipeline.
- Match the track tile interaction: whole tile clickable, selected border, and text fallback if artwork cannot be loaded.
- Preserve the rule that characters claimed by other players cannot be selected.

## Key findings

- [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:414) currently draws the character combo using `localCharacter`, `taken`, [`NetSession::SetCharacter()`](src/engine/network/NetSession.h:1), and the saved `gMultiplayer.Character` setting.
- [`update_objects.c`](src/update_objects.c:118) contains 32x32 CI8 portrait textures with RGBA16 TLUT palettes. The resource paths are declared in [`common_data.h`](include/assets/textures/common_data.h:179) and indexed by character ID in [`gPortraitTextures`](src/update_objects.c:122) and [`gPortraitTLUTs`](src/update_objects.c:118).
- [`Fast3dGui::LoadGuiTexture()`](libultraship/src/fast/Fast3dGui.cpp:578) already accepts a palette path and converts CI4, but its switch has no `Palette8bpp` case, so CI8 portraits currently fall through to the unsupported-type warning.
- [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:74) contains the existing cached GUI texture loading pattern used by track previews.
- The track tile implementation in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:597) provides the layout and selected-border pattern, but character selection is single-choice rather than multi-select.
- The current character combo disables `taken[c]` and calls `net.SetCharacter((uint8_t) c)` followed by saving `gMultiplayer.Character`; the tile picker must preserve both behaviors.

## Tasks

- [x] 1. Inspect character artwork resources and identify the smallest existing loading/conversion path (files: [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp), [`Fast3dGui.cpp`](libultraship/src/fast/Fast3dGui.cpp)).
- [x] 2. Add CI8 palette conversion to the existing GUI texture loader (files: [`Fast3dGui.cpp`](libultraship/src/fast/Fast3dGui.cpp:656)).
- [x] 3. Implement the character tile grid while preserving single selection, taken tiles, and saved selection (files: [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:463)).
- [x] 4. Run [`build_check.bat`](build_check.bat): `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.

## Rejoin character preference (2026-12-21)

- **Request (verbatim):** "the client should primarly rejoin with the same character unless it is taken, or at least have that selected in the lobby. but he should be able to change to a CPU character. the same character selection screen as in the beginning."
- **Goal:** A rejoining client prefers its saved character. If another player or CPU already owns it, the client falls back to an available character and can choose any available character, including a CPU character, in the same lobby tile picker.
- **Decisions:** Keep character selection host-authoritative and preserve the existing lobby selection rules. Reuse the saved `gMultiplayer.Character` preference; do not add a second preference store.
- **Key findings:** [`NetSession::HandleHello()`](src/engine/network/NetSession.cpp:1248) assigns `FirstFreeCharacter()` immediately. [`NetSession::JoinGame()`](src/engine/network/NetSession.cpp:124) sends no character preference. [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:446) attempts to restore the saved character once after entering the lobby, and the tile picker can select any available character.
- **Tasks:**
  - [x] 5. Trace the hello/welcome/select wire format and existing tests; use the existing Select packet without a protocol-version change.
  - [x] 6. Implement saved-character preference on rejoin without blocking later lobby changes ([`NetSession.cpp`](src/engine/network/NetSession.cpp:1312)).
  - [x] 7. Add a focused Select packet round-trip check in [`net_selfcheck.cpp`](tests/net_selfcheck.cpp:43) and run [`build_check.bat`](build_check.bat).
- **Attempt 1:** send `Select` immediately after `Hello` using `gMultiplayer.Character` > build and packet self-check passed, but the host may not have assigned the client slot yet. Review found the request should be sent after `Welcome`.
- **Attempt 2:** move the saved-character request into `HandleWelcome()` after `mLocalSlot` is assigned, and limit the lobby’s automatic restore to the host so it cannot duplicate or override the client’s rejoin request > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.

## Lobby roster portraits (2026-12-21)

- **Request (verbatim):** "the maps have a nice preview, why not the players in the multiplayer menu?"
- **Expected:** The multiplayer lobby roster shows each player's character portrait next to their name, matching the new character tile previews.
- **Implementation:** Reuse [`LoadCharacterPreview()`](src/port/ui/MultiplayerWindow.cpp:172) in the existing roster loop at [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:395), with the existing name/character text retained as fallback.
- **Verification:** [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`. In-game portrait layout remains unverified. Changes remain uncommitted.

## Next step

Build and visually verify the character portraits in the lobby roster and tile picker, plus the two-instance rejoin behavior. The rejoin, character picker, CI8 loader, and roster portrait changes remain uncommitted.

## Open questions / blockers

- No new assets or dependencies are planned. Visual verification of portrait colors and tile layout remains pending.
