# Plan: Character tile picker

## Goal
Replace the lobby character combo with an image-and-name tile grid, with a visible selected border and the existing taken-character behavior. Preserve single-choice selection, the current lobby update and persistence flow, saved-character rejoin preference, and roster portraits. Current visual and runtime verification remains pending.

## Decisions
- Reuse character IDs, names, [`NetSession.SetCharacter()`](../src/engine/network/NetSession.h:1), and the saved `gMultiplayer.Character` setting; no protocol or networking changes.
- Reuse existing character artwork; do not create a new asset-generation pipeline.
- Match the track tile interaction: whole tile clickable, selected border, and text fallback if artwork cannot be loaded.
- Characters claimed by other players or CPUs cannot be selected. A rejoining client prefers its saved character unless it is taken, falls back to an available character when necessary, and can choose any available character, including a CPU character, in the same lobby tile picker.
- Keep selection host-authoritative and preserve the existing lobby rules; reuse the saved character preference rather than adding another store.

## Key findings
- [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:414) records the character selector integration using `localCharacter`, `taken`, [`NetSession::SetCharacter()`](../src/engine/network/NetSession.h:1), and `gMultiplayer.Character`.
- [`update_objects.c`](../src/update_objects.c:118) contains 32x32 CI8 portrait textures with RGBA16 TLUT palettes. Resource paths are declared in [`common_data.h`](../include/assets/textures/common_data.h:179) and indexed by character ID through the portrait tables in [`update_objects.c`](../src/update_objects.c:122).
- [`Fast3dGui::LoadGuiTexture()`](../libultraship/src/fast/Fast3dGui.cpp:578) is the existing GUI texture loader; CI8 palette conversion was added during implementation. No new dependency or asset pipeline is needed.
- [`NetSession::HandleHello()`](../src/engine/network/NetSession.cpp:1248) initially assigns `FirstFreeCharacter()`, while [`NetSession::JoinGame()`](../src/engine/network/NetSession.cpp:124) sends no character preference. The final rejoin flow sends the saved-character request after `Welcome`, once the local slot is assigned; the lobby's automatic restore is limited to the host so it cannot duplicate or override that request.
- [`LoadCharacterPreview()`](../src/port/ui/MultiplayerWindow.cpp:172) is reused in the roster loop at [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:395), retaining the existing name/character text as fallback.

## Completed work
- [x] Inspected character artwork and added CI8 palette conversion to the existing GUI texture loader.
- [x] Implemented the single-choice character tile grid with taken-tile handling, saved selection, visible selected border, and text fallback.
- [x] Implemented saved-character rejoin preference after `Welcome`, without blocking later lobby changes or adding a protocol-version change.
- [x] Added a focused Select packet round-trip check in [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp:43).
- [x] Added roster portraits using the existing preview loader with name/character text fallback.
- [x] Historical [`build_check.bat`](../build_check.bat) runs recorded `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`; these are implementation-history results, not current runtime verification.

## Canonical requests
- Rejoin character preference (verbatim): "the client should primarly rejoin with the same character unless it is taken, or at least have that selected in the lobby. but he should be able to change to a CPU character. the same character selection screen as in the beginning."
- Roster portraits (verbatim): "the maps have a nice preview, why not the players in the multiplayer menu?"

## Next step
Visual and runtime verification remains pending for portrait colors, tile layout, selected borders, text fallback, roster portrait layout, and two-instance rejoin behavior. In particular, confirm the saved character is preferred when available, fallback works when it is taken, and a CPU character can still be selected later.

No build or runtime check was run for this documentation-only compaction. Changes remain uncommitted; unrelated pre-existing changes, including `libultraship`, must be preserved.

## Open questions / blockers
- No new assets or dependencies are planned. Visual verification of portrait colors and tile layout remains pending.
