# Plan: Battle window layout matching ranking window

## Goal
Apply the ranking-window layout corrections to battle mode: smaller overall scale/font, full kart/points default height, top-left default position, default width fitting player names, and mouse resizing in both dimensions. Done when battle mode matches those corrections and build/self-checks pass.

## Decisions
- Handle this as a separate battle-window layout request.
- Reuse the ranking window’s existing layout behavior rather than introducing a new abstraction.
- Do not commit automatically.

## Key findings
- [`src/port/ui/NetOverlay.cpp`](src/port/ui/NetOverlay.cpp) > `NetOverlayWindow::Draw()`: the normal ranking path uses a 0.75 HUD scale, a top-left `ImGuiCond_Appearing` default, full kart/points default height, roster-wide name width, and mouse resizing.
- [`src/port/ui/NetOverlay.cpp`](src/port/ui/NetOverlay.cpp) > `DrawBattleLiveBox()`: battle mode used the full HUD scale, forced position/size every frame, and had `NoTitleBar`, `NoResize`, `NoMove`, and `NoScrollbar`. Its name width only included rows already present. It needs the same corrections, not a new abstraction.

## Tasks
- [x] 1. Compare the ranking and battle live-board layout code (files: [`src/port/ui/NetOverlay.cpp`](src/port/ui/NetOverlay.cpp)).
- [x] 2. Apply the ranking corrections to the battle live board and run [`build_check.bat`](build_check.bat).

## Next step
Visually verify the battle live board’s scale, top-left default, name-fitting width, and resizing. No automatic commit was made.

## Implementation record
- Applied the ranking path’s 0.75 HUD/font scale to the battle live board.
- Added the occupied-roster name width calculation with the same 10-character display limit.
- Changed the default to full kart/points height, top-left `ImGuiCond_Appearing` positioning, and viewport-bounded minimum constraints.
- Removed `NoResize`, `NoMove`, and `NoScrollbar`, retaining `NoSavedSettings`; rows now follow the actual window width.
- Corrected the initial `mIsVisible` mistake by restoring `nullptr` visibility in the free function.
- [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

## Open questions / blockers
- The battle name/balloon overlap is tracked separately in [`plans/bugfix-battle-name-balloon-overlap.md`](plans/bugfix-battle-name-balloon-overlap.md).
