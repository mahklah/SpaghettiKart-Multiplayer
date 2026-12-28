# Plan: default item drop percentages show zero

## Goal
Determine why the item-rule rank sliders show a default percentage of 0 everywhere, trace the actual active item table and weight calculation, and correct the root cause without changing default item behavior.

## Decisions
- Record the complaint before code exploration, per bug-intake workflow.
- Investigate the live default table and the UI lookup separately; do not assume the item weights are zero.
- Keep changes minimal and use the quiet [`build_check.bat`](build_check.bat) wrapper for validation.
- Do not commit automatically.

## Bugs

### Default drop percentage is zero everywhere (2026-12-28): fixed in code, build checked; runtime verification pending
- **Complaint (verbatim):** why is default percentage everywhere 0? can you dig how it actually is now?
- **Expected vs actual:** Expected: each rank slider shows the real default drop percentage from the active item table; actual: the displayed default is 0 everywhere.
- **Cause:** [`DefaultDropPercent()`](src/port/ui/MultiplayerWindow.cpp:377) reads `RaceManager::GetHumanItemTable()`, but [`RaceManager::SetItemTables()`](src/engine/RaceManager.cpp:145) is called from [`RaceManager::PreInit()`](src/engine/RaceManager.cpp:72) during race setup. In the multiplayer menu the active table is therefore null, and the helper returns 0. The registered weights in [`RegisterHumanItemTable()`](src/engine/registry/RegisterItemTables.cpp:40) are nonzero.
- **Attempts:**
  1. Complaint recorded before code exploration, per bug-intake workflow.
  2. Traced [`DefaultDropPercent()`](src/port/ui/MultiplayerWindow.cpp:377), [`RandomItemTable::DropPercent()`](src/engine/RandomItemTable.cpp:89), registry initialization, and [`RaceManager::SetItemTables()`](src/engine/RaceManager.cpp:145). Confirmed the menu lookup has no active table and can fall back to the registered `mk:human_grand_prix` table. Fix applied; quiet build verification is next.
- **Fix:** use the active human table when available and otherwise fall back to the registered default human Grand Prix table in [`DefaultDropPercent()`](src/port/ui/MultiplayerWindow.cpp:377). This preserves real default percentages without changing item rolls.

## Tasks
- [x] 1. Read the relevant plan and inspect the current default-table selection and percentage code.
- [x] 2. Identify why the UI receives zero and apply the smallest root-cause fix if confirmed. Added fallback to the registered `mk:human_grand_prix` table when the race’s active table is unavailable.
- [x] 3. Run the quiet build/self-check and record the result and remaining runtime verification. Console printed `OK`; full output is in [`logs\build_check.log`](logs\build_check.log).

## Next step
Verify in the running multiplayer menu that a newly added rule shows real default percentages instead of 0. The build and self-checks pass; runtime verification remains pending.

## Open questions / blockers
- No runtime log or screenshot was supplied; the source-level cause is not yet confirmed.
