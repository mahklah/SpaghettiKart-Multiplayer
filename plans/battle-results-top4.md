# Plan: Battle results top 4 and post-match remaining-player menu

## Goal
Show only the top 4 players on the N64-style Battle result screen, then show the remaining players in the existing post-match multiplayer menu. The prior implementation checklist is complete; current visual and runtime verification remains pending.

## Decisions
- Keep the existing N64 portrait, celebration, and defeat visuals; do not restore the stock four-player-only stock menu.
- Keep winner-first elimination ordering and the full result data.
- Use the existing post-match overlay/menu; no new scene or protocol packet is needed.

## Key findings
- [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) builds winner-first rows from the host's Battle result payload and participant fallback. The N64-style board is capped at ranks 1–4 without discarding the full standings.
- [`NetProtocol.h`](../src/engine/network/NetProtocol.h) retains the full winner, eliminated, and survivor order; no wire-format change is needed for the top-4 display.
- [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) consumes the result and returns the session to the lobby. The result survives in the session until the next Start resets it.
- [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp) provides the existing lobby/post-match menu for the remaining standings. [`ImguiUI.cpp`](../src/port/ui/ImguiUI.cpp) registers the overlay used by the game-framebuffer pass.

## Completed work
- [x] Traced result ordering, overlay lifecycle, and the post-match menu.
- [x] Capped only the N64-style result board at the top 4 while retaining full result data.
- [x] Showed the remaining players in the existing post-main-menu standings menu.
- [x] The prior implementation checklist marked the [`build_check.bat`](../build_check.bat) step complete. This compaction did not run a build or runtime check and claims no current verification result.

## Next step
Manual two-rig verification remains pending: confirm that the N64-style board shows only ranks 1–4 and that the multiplayer/post-match menu shows ranks 5–8 with names and optional hit counts. Offline behavior and stored result data are unchanged by the recorded implementation.

No build or runtime check was run for this documentation-only compaction.

## Open questions / blockers
- The return seam goes to the multiplayer lobby/start menu rather than a separate title-menu scene; the existing post-match menu remains the location for the remaining players.
