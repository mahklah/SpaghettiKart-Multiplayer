# Bugfix: Other players' ghosts visible on the minimap

## Complaints (verbatim, owner order 2026-12-20)

1. "remove the ghosts from the minimap for other players"

## Bug 38: detonated player ghosts are drawn on the minimap

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: other players' ghost/detonated karts are not drawn on the minimap, while the local player's own presentation remains unchanged unless the code shows that the same filtering is required.
- Actual: `func_8004F3E4` in `src/render_objects.c` draws Battle minimap markers for existing karts. Its Battle branch skips inactive rows and active ghost bombs, but does not skip the separate post-detonation roaming-ghost state, so those ghosts remain eligible for minimap rendering.
- Minimal code area: minimap player/dot rendering and the existing player/ghost state used by Battle netplay.
- Cause: the Battle minimap loop filters only `PLAYER_EXISTS` and `PLAYER_UNKNOWN_0x40`; it does not filter the detonated-ghost flags used by the netplay puppet state.
- Attempts:
  1. Located `func_8004F3E4` and its Battle branch in `src/render_objects.c:2719`. The branch skips inactive karts and `PLAYER_UNKNOWN_0x40` active bombs, but allows post-detonation ghosts through.
  2. Added a Battle-only guard to `src/render_objects.c` that skips other netplay players' post-detonation ghost markers using `PLAYER_INVISIBLE_OR_BOMB`, no active-bomb flag, and negative balloon count. The local player's marker and active-kart markers remain. Build result pending.
- Fix: other netplay players' post-detonation ghost markers are skipped in the Battle minimap loop. Active karts and the local player's own marker remain. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Next step

Runtime verification through `netplay/classic_pair.bat` is still required. The new source and plan changes are uncommitted for owner review.
