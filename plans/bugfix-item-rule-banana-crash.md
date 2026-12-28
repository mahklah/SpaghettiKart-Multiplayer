# Bugfix: item-rule selection crashes after choosing Banana

## Goal
Find and fix the crash that occurs after selecting **Banana** while adding an item rule, without changing unrelated item-rule behavior.

## Bugs

### Banana item-rule selection crash (2026-12-28): fixed in code, build checked; runtime verification pending
- **Complaint (verbatim):** i tried to add an item rule, after selecting "banana" it crashed
- **Expected vs actual:** Expected: selecting Banana creates/edits a Limit rule and shows its rank options; actual: the game crashes immediately after selection.
- **Cause:** [`DefaultDropPercent()`](src/port/ui/MultiplayerWindow.cpp:377) called `GetHumanItemTable()` without checking the active table. In the multiplayer menu the table can be null, so selecting Banana dereferenced it and crashed.
- **Attempts:**
  1. Complaint recorded before code exploration, per bug-intake workflow.
  2. Traced selection, [`DefaultDropPercent()`](src/port/ui/MultiplayerWindow.cpp:377), [`RandomItemTable::DropPercent()`](src/engine/RandomItemTable.cpp:89), and race-manager initialization. Confirmed the active human item table can be null and made the lookup safe. The first guard also exposed a duplicate race-manager member and uninitialized item-table pointers; those were corrected instead of keeping the unnecessary public member.
- **Fix:** initialize [`mHumanItemTable`](src/engine/RaceManager.h:49) and [`mCPUItemTable`](src/engine/RaceManager.h:50) to `nullptr`, and make [`DefaultDropPercent()`](src/port/ui/MultiplayerWindow.cpp:377) return `0` when no active human table exists. Restored [`RaceManagerInstance`](src/engine/World.h:140) to its original private declaration. Runtime selection verification remains pending.

## Tasks
- [x] 1. Inspect only the Banana selection and default drop-percent path.
- [x] 2. Apply the smallest root-cause fix and run the quiet [`build_check.bat`](build_check.bat) check. Console printed `OK`; full output is in [`logs\build_check.log`](logs\build_check.log).
- [x] 3. Record the cause, fix, and verification result here.

## Next step
Verify in the running multiplayer menu that selecting Banana creates a Limit rule without crashing and shows its rank options. The build and self-checks pass; runtime selection verification remains pending.

## Open questions / blockers
- No crash log or stack trace was supplied; source-level cause is not yet confirmed.
