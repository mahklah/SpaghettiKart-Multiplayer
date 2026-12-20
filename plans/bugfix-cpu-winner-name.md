# Bugfix: CPU winner shown as character only

## Complaints (verbatim, owner order 2026-12-20)

1. "if all human players die it says "Mario WINS" (which is probaly the last human player, but it doesn't say the name) instead it should say "CPU (Toad) WINS" or whatever the character is"

## Bug 39: CPU-only winner name lacks CPU identity

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: when every human player is eliminated and a CPU winner remains, the winner banner identifies the CPU and character, such as `CPU (Toad) WINS`, rather than only `Mario WINS`.
- Actual: the reported banner uses the character name without the CPU identity, and may also reflect an incorrect winner slot.
- Minimal code area: Battle winner selection and winner-banner name selection.
- Cause: `DrawBattleWinBanner` handles a human winner through `net.Slot(winnerSlot).name`, but for an unclaimed CPU slot it reads `net.Slot(winnerSlot).character`. That slot is unused and retains its default character (`Mario`). The actual CPU character is already captured per lobby slot through `BattleResultCharacter` for the result screen. The earlier `plans/bugfix-net-battle.md` Bug 16 records the same CPU-filler fallback evidence.
- Attempts:
  1. Traced `NetPuppet::TickBattle` and `DrawBattleWinBanner`: the host selects a living CPU correctly; the banner then falls back to the unused roster slot's default `character` instead of the captured result character. Reused the existing `BattleResultCharacter` lookup and will format unused winners as `CPU (<character>)` while preserving human names. Build result pending.
- Fix: `DrawBattleWinBanner` now uses `BattleResultCharacter` for unclaimed CPU slots and formats them as `CPU (<character>) WINS`. Human winner names remain unchanged. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).

## Next step

Runtime verification through `netplay/classic_pair.bat` is still required. The new source and plan changes are uncommitted for owner review.
