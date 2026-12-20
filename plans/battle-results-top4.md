# Plan: Battle results top 4 and post-match remaining-player menu

## Goal
Show only the top 4 players on the N64-style Battle result screen, then show the remaining players in a menu after returning to the main menu. Done when the result board is capped at 4 and the full standings remain available after the return to the main menu, with a green build.

## Decisions
- Keep the existing N64 portrait/celebration/defeat visuals; do not restore the stock four-player-only stock menu.
- Keep the current winner-first elimination ordering in `BattleResultOrder`.
- Use the existing post-match overlay/menu rather than adding a new scene or protocol packet.

## Key findings
- `src/port/ui/NetOverlay.cpp` > `DrawBattleBoard`: currently renders every row returned by `BattleResultRows` and remains available in the lobby until dismissed or the next Battle starts.
- `src/port/ui/NetOverlay.cpp` > `BattleResultRows`: builds winner-first rows from the host's BattleOver payload and participant fallback.
- `src/engine/network/NetProtocol.h` > `BattleResultOrder`: produces the full winner/eliminated/survivor order; no wire-format change is needed for the top-4 display.
- `src/engine/network/NetPuppet.cpp` > `NetBattleShouldExitToLobby`: consumes the result and returns the session to the lobby; the result survives in the session until the next Start resets it.
- `src/port/ui/MultiplayerWindow.cpp` > `DrawSessionWidgets`: existing lobby/post-match menu; suitable for the full standings without a new scene or packet.
- `src/port/ui/ImguiUI.cpp` > `SetupGuiElements`: registers the NetOverlayWindow used by the game-framebuffer overlay pass.

## Tasks
- [x] 1. Trace `DrawBattleBoard`, `NetBattleShouldExitToLobby`, and the main-menu overlay lifecycle (files: `src/port/ui/NetOverlay.cpp`, `src/engine/network/NetPuppet.cpp`, `src/port/ui/ImguiUI.cpp`, `src/port/ui/MultiplayerWindow.cpp`).
- [x] 2. Cap only the N64-style result board at the top 4 without losing the full result data (files: `src/port/ui/NetOverlay.cpp`).
- [x] 3. Show the remaining players in the post-main-menu standings menu (files: `src/port/ui/MultiplayerWindow.cpp`).
- [x] 4. Run `build_check.bat`, update this plan with verification status, and leave all changes uncommitted.

## Next step
Manual two-rig verification: confirm the N64-style board shows only ranks 1–4, and the multiplayer/post-match menu shows ranks 5–8 with names and optional hit counts. Offline behavior and stored result data are unchanged.

## Open questions / blockers
- The existing return seam goes to the multiplayer lobby/start menu rather than a separate title-menu scene. Use that existing post-match menu for the remaining players; do not add a new scene.
