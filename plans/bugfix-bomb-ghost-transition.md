# Bugfix: Bomb turns into a ghost when a kart drives into it

## Complaints (verbatim, owner order 2026-12-20)

1. "if somebody drives into a bomb, the bomb will also dissappear (turn into a ghost)"
2. "what did you do? the point of the bomb is, to have one shot to remove a balloon from another player. if i as an alive player drive into the bomb from behind, we both detonate, i loose a balloon and the bomb dies (turns into a ghost)"

## Owner clarification (2026-12-20)

The intended behavior is a mutual detonation: the alive player loses one balloon, and the bomb also completes its ghost transition. My previous edit incorrectly suppressed that detonation and must be reverted.

## Bug 40: kart collision incorrectly detonates another player's bomb

- Status: reverted incorrect edit; intended behavior restored, build green
- Complaint: new request item 1, verbatim above.
- Expected: when a kart drives into another player's active bomb, only the intended collision/damage behavior occurs; the other player's bomb must not independently disappear and turn into a ghost.
- Actual: the bomb is reported to disappear and become a ghost after a kart drives into it.
- Minimal code area: netplay BombKart collision handling and the existing bomb-to-ghost transition, once the shared collision path is identified.
- Cause: `func_802903D8` bomb-vs-live branches call `func_8008FC1C` on the bomb operand whenever that machine owns the bomb. That starts `NetBattleGhostReset` and the bomb-to-ghost transition on every contact, independently of the live kart's balloon loss. The owner now explicitly wants the active bomb to remain after a kart drives into it.
- Attempts:
  1. Located `func_8008FC1C` calls in `src/racing/race_logic.c`: bomb+bomb contacts detonate each owned bomb; bomb+live contacts also call `func_8008FC1C` on the bomb operand when `oneLocal`/`twoLocal` is true. `func_8008FC1C` in `src/effects.c` starts `NetBattleGhostReset` for netplay. This confirmed the reported bomb disappearing on contact.
  2. Narrowed only the bomb-vs-live branches: removed their `func_8008FC1C` detonation calls while preserving the live kart's `VERTICAL_TUMBLE_TRIGGER`, hit reporting, sound, and ownership rules. Left the separate bomb+bomb branch unchanged. Updated the branch comments from `tumble+reset` to `tumble`. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  3. Review found attempt 2 also removed the bomb's existing tumble reaction. Restored `playerOne->triggers |= VERTICAL_TUMBLE_TRIGGER` when the bomb operand is local and the equivalent `playerTwo` case, while leaving `func_8008FC1C` removed only from the bomb+live branches. Updated the remaining hit-reporting comment. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: reverted the incorrect bomb+live suppression with `git checkout -- src/racing/race_logic.c`. The original behavior is restored: the alive kart receives `VERTICAL_TUMBLE_TRIGGER` and loses a balloon, while `func_8008FC1C` detonates the bomb and starts its ghost transition. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`). No BombKart source change remains in this bug's working diff.

## Next step

Confirm through `netplay/classic_pair.bat` that the alive player loses a balloon and the bomb turns into a ghost. The bug plan itself remains uncommitted for owner review.
