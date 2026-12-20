# Bugfix: Battle result screen not visible / vanilla score screen existence

## Complaints (verbatim, owner order 2026-12-20)

1. "it changed nothing. is that even there? i'm fine if it is impossible to get the vanilla battle score screen"

## Bug 30: top-4 and remaining-player changes are not visible

- Status: investigated, no code defect found; owner accepted that vanilla activation is not required
- Complaint: the owner reports that the previous top-4/remaining-player changes produced no visible change, and asks whether the vanilla Battle score screen exists at all.
- Expected: the current source should produce a visible top-4 result screen and a post-match menu for ranks 5–8; if the vanilla score screen cannot be activated, the limitation should be identified precisely.
- Actual: no visible change was observed by the owner. Source inspection confirms that the top-4 cap and ranks-5–8 menu code exist in `src/port/ui/NetOverlay.cpp` and `src/port/ui/MultiplayerWindow.cpp`.
- Minimal code area: Battle result activation, result-board rendering, and post-match menu rendering.
- Attempts:
  1. Traced `Gui::DrawMenu()` in `libultraship/src/ship/window/gui/Gui.cpp`: it calls `windowIter.second->Draw()` for every registered window. `NetOverlayWindow` is registered in `src/port/ui/ImguiUI.cpp`, so its custom `Draw()` is invoked.
  2. Traced `BattleOver` activation in `src/engine/network/NetSession.cpp` and the return seam in `src/engine/network/NetPuppet.cpp`: `ApplyBattleOver()` sets `mBattleResultValid`, and `ConsumeBattleExitToLobby()` returns the session to `Lobby` without clearing `mBattleResultValid`.
  3. Verified the built executable is `build/x64/Release/Spaghettify.exe`; the launcher copies that binary into each netplay instance. No executable was present in `x64/Release` or `x64/Debug`.
  4. Confirmed with the owner that every test uses `netplay/classic_pair.bat`; checked the build, host, and client executables: all have the same size and timestamp.
  5. Inspected the actual host and client logs: both contain `BattleOver applied`, `battle portrait board open ... rows=3`, and `battle exit seam`. The test had 3 result rows, so capping at 4 and listing rows 5–8 necessarily changes nothing visible.
- Cause: the result board is present and activated. The observed test simply did not have more than 4 players, so the previous top-4/remaining-player edits had no visible effect. The stock N64 menu is also present, but netplay explicitly suppresses it and its stock layout only supports 2/3/4 players.
- Fix: no further code change is needed for this report. The custom result board and post-match menu are present and active; the vanilla stock menu was not enabled because the owner accepted that it may be impossible to activate it.

## Test setup (owner confirmed)

- The owner always tests through `netplay/classic_pair.bat`, using the self-contained `netplay/host` and `netplay/client` instances.
- `netplay/README.txt` explicitly warns that an apparently missing change often means an instance is still running an older executable; open game windows can lock the executable and make the launcher's sync fail.
- The launcher copies `build/x64/Release/Spaghettify.exe` into each instance before launching. The host/client timestamps must therefore be compared with the build executable before further source changes.

## New requests (verbatim, owner order 2026-12-20)

1. "if only CPU players are left in BATTLE mode, end the game."
2. "if there are less or more than 4 players, MAKE IT WORK SOMEHOW. like the original end screen. with the boxes, the happy frown face. just lower or extend it"

## Bug 31: CPU-only Battle should end the match

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: when only CPU players remain in Battle mode, the match ends instead of continuing with no human driver left.
- Actual: `update_player_battle_status` only ends when one kart or no karts remain alive. If all human participants are eliminated while multiple CPU karts remain, the match continues.
- Minimal code area: host-only Battle-end detection in `NetPuppet::TickBattle`, using the existing lobby `used` flag to distinguish human participants from AI fillers and remote human puppets.
- Cause: the engine's alive/dead count does not include participant ownership, so a CPU-only remainder is not recognized as a completed human match.
- Attempts:
  1. Added `BattleCpuOnlyWinner` to the pure protocol helpers and called it from the host's `TickBattle` before the `RACE_FINISHED` check. It uses lobby `used` flags for human ownership, selects the first living CPU, and enters the existing `func_8028E028`/`HostFinishBattle` result flow. Added self-checks for CPU-only, living-human, all-dead, and absent-kart cases. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: CPU-only Battle termination is implemented with the existing result pipeline. Runtime verification on `classic_pair.bat` is still required.

## Bug 32: adaptive original-style Battle result screen

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 2, verbatim above.
- Expected: for fewer or more than 4 players, show an original-style end screen with portrait boxes and happy/sad faces, adapting its layout vertically instead of assuming exactly 4 players.
- Actual: `DrawBattleBoard` caps the result at `kBattleResultTopRows` (4) and lays rows out as one vertical list. The separate remaining-player menu only helps when there are more than 4, and cannot provide the requested portrait-box result screen for fewer or more players.
- Cause: the result presentation assumes a fixed top-4 list instead of deriving columns and rows from the actual participant count.
- Minimal code area: `DrawBattleBoard`, `BattleResultFace`, and removal of the duplicate remaining-player menu.
- Design: render every result row in a grid with at most four portrait boxes per row. Fewer than four players use fewer columns; five to eight use a second row. Reuse `BattleResultFace` for the existing happy winner and sad eliminated faces and `CharacterColor` for card borders/names. Remove the separate remaining-player menu to avoid duplicate standings.
- Attempts:
  1. Replaced the top-4 cap with an adaptive portrait grid: up to four colored portrait boxes per row, with additional rows for five to eight players. Reused `BattleResultFace` for happy/sad faces and `CharacterColor` for card borders and names. Removed the separate remaining-player menu and its declaration/call to avoid duplicate standings. Review found a zero-result divide-by-zero edge case; added an early return for empty result rows. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: adaptive portrait-grid result screen is implemented. Runtime verification with fewer and greater than four participants is still required.

## New request (verbatim, owner order 2026-12-20)

1. "hmm ok that looks better now, i think it is not possible to get the actual N64 battle end screen here. so lets go with this. you can keep that screen and expand it with stats, like hit count and time alive."

## Bug 33: Battle result cards need hit count and time alive stats

- Status: implemented, build green, runtime verification pending
- Key findings: `NetSession::mBattleHits` already stores hits landed by attacker lobby slot and is reset on a fresh Battle. `NetPuppet::TickBattle` records each kart's first elimination and knows the host's `gCourseTimer`; `BattleOverPayload` currently carries only winner and elimination order, so clients cannot reconstruct exact time-alive after the scene resets. The adaptive cards in `NetOverlay.cpp` currently show rank, portrait, and name only.
- Design: append per-slot hit counts and host-authoritative alive milliseconds to `BattleOverPayload`, bump the wire protocol, copy them into session result state on `ApplyBattleOver`, record elimination time on the host, and use the match-end timer for participants still alive. Render `Hits` and `Alive` on each adaptive card without changing the grid's four-column limit.
- Complaint: new request item 1, verbatim above.
- Expected: keep the adaptive portrait result screen and add each participant's hit count and time alive to the result cards.
- Actual: the adaptive grid shows rank, portrait, and name, but no hit count or time-alive statistic.
- Minimal code area: result-row construction in `src/port/ui/NetOverlay.cpp`, Battle result/session data in `src/engine/network/NetSession.*` and `src/engine/network/NetPuppet.cpp`, and result ordering/timing helpers if needed.
- Attempts:
  1. Bumped the wire protocol to v30 and appended per-slot hit counts and `uint32_t` alive-centiseconds to `BattleOverPayload`. Added session result storage, host collection at elimination/match end, `HostFinishBattle` plumbing, and card text showing `Hits` and `Alive` as `M:SS`. Added protocol round-trip checks for hit count and time-alive. Build failed with C2665 because the formatted stats were passed directly as the draw-text format argument.
  2. Formatted the stats into a local character buffer before drawing, moved timing storage to file scope, removed an unused match-end variable, and reset timing storage in both race-start and session-reset paths. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: hit count and host-authoritative time-alive stats are implemented on the adaptive result cards. Runtime verification through `classic_pair.bat` is still required.

## New request (verbatim, owner order 2026-12-20)

1. "scale it to screen, it's an end screen, make it big"

## Bug 34: Battle result screen should fill the viewport

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: the adaptive Battle result screen is large enough to serve as an end screen and scales with the available screen size.
- Actual: the current portrait grid has small fixed card dimensions and a compact panel.
- Minimal code area: `DrawBattleBoard` viewport/card sizing in `src/port/ui/NetOverlay.cpp`.
- Cause: `blockW`/`blockH` are derived from fixed `cardW`, `faceSize`, and row height, so the result screen remains compact even on a large viewport.
- Attempts:
  1. Sized the result panel to most of the available viewport and derived card width/height from the actual columns and rows. Kept the adaptive four-column grid, existing happy/sad faces, and hit/time-alive stats, with minimum readable dimensions. Review found the portrait could exceed its card; constrained it to card width and reserved space for name/stats below the portrait. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: viewport-scaled Battle result screen is implemented. Runtime verification through `classic_pair.bat` is still required.

## New requests (verbatim, owner order 2026-12-20)

1. "the score screen is now persistent i cannot click it away. it looks bad and should be a little smaller. also balloons remaining should go in there"
2. "i don't like that i goes back to main menu at all. people click around. maybe just freeze/pause the game for everyone and let the host start a new game. the host should jump into the multiplayer menu after a game ended."

## Bug 35: result screen dismissibility, size, and remaining balloons

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: the result screen is dismissible, less dominant than the current full-viewport version, and shows balloons remaining for each participant.
- Actual: the current result board can remain on screen and the latest sizing made it larger without a clear dismissal path; remaining balloons are not shown on its cards.
- Minimal code area: `DrawBattleBoard`, `BattleResultRows`, result payload/session stats, and result-card layout.
- Design: bump the wire protocol to v31 for host-authoritative remaining balloons, add a visible Close button with click dismissal, cap the panel to a moderate maximum size, and display `balloons remaining` alongside hits and time alive.
- Attempts:
  1. Added `balloonsRemaining` to `BattleOverPayload` and session result state, populated it in `TickBattle`, added a Close button/click path, reduced the maximum panel size, and rendered remaining balloons on each card. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  2. Review found the first calculation displayed one balloon for eliminated karts and the size cap still grew with the window. Changed remaining balloons to `0..3`, displayed the value directly, and capped the panel at 1100x650 pixels independent of window scale. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: dismissible, moderately sized result screen with remaining balloons is implemented. Runtime verification through `classic_pair.bat` is still required.

## Bug 36: stay in the frozen Battle scene and let the host start again

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 2, verbatim above.
- Expected: after a game ends, freeze/pause the game for everyone instead of returning everyone to the main menu; the host should go to the multiplayer menu and be able to start a new game.
- Actual: the current exit seam returns the session to `Lobby` and triggers `MAIN_MENU_FROM_QUIT`, so players leave the Battle scene and can click around.
- Minimal code area: `NetSession::ConsumeBattleExitToLobby`, `NetBattleShouldExitToLobby`, the race exit seam in `src/racing/race_logic.c`, and host multiplayer menu/start flow.
- Attempts:
  1. Added `SessionState::BattleResultHold`, a hold entry/exit path, a C bridge, and a frozen render branch. Added host-only multiplayer-menu opening and allowed `StartBattle`/`ArmRaceHost` from the hold state. The first build failed with C2065 because `sBattleResultMenuOpened` was declared after its first use; moved the declaration before `OpenMultiplayerMenu` and placed the C++ GUI include outside the C include block. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  2. Lifecycle review found `RaceSceneLive()` excluded the hold state, causing `NetPuppet::Tick` to reset the ended scene. Included `BattleResultHold` in `RaceSceneLive`, made the tick hold without pacing, and allowed the host's multiplayer menu to open in both hold and lobby states so `StartBattle` can restart. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
- Fix: frozen Battle result hold, host-only multiplayer-menu opening, and restart path are implemented. Runtime verification through `classic_pair.bat` is still required.

## New request (verbatim, owner order 2026-12-20)

1. "for the close button, you also need to offer a button on the controller, most players play it with a controller, it needs to correspond their controller mapping."
2. "start + b is sufficient. the cryptic input of the controller is useless"

## Bug 37: result screen Close should support the mapped controller button

- Status: implemented, build green, runtime verification pending
- Complaint: new request item 1, verbatim above.
- Expected: the result screen offers a Close action through the player's existing controller mapping, in addition to the mouse Close button. The owner's follow-up makes the intended shortcut a simple Start + B combination and rejects the cryptic mapped-button hint.
- Actual: the current implementation accepts Start or B independently and displays mapped button names such as physical device labels, which the owner finds cryptic.
- Minimal code area: `DrawBattleBoard` input handling in `src/port/ui/NetOverlay.cpp` and the existing controller/button mapping helpers.
- Attempts:
  1. Read the existing mapped `OSContPad` button state from the player-one controller and added Close dismissal for mapped Start or B. The Close button now displays the registered Start and B names from the input mapping, reusing the existing controller configuration instead of adding a new binding. The first build failed with C2065 because `dismissPos` and `dismissSize` were used before declaration; moved the controller/mouse close check after their geometry declarations. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  2. Review found the first controller path tested held `OSContPad.button` state, which could dismiss the result screen from a button held during gameplay. Switched dismissal to the engine's mapped `buttonPressed` edge and retained the registered Start/B names for the hint. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`).
  3. Follow-up: replaced the independent Start/B actions with a Start + B combination and replaced the mapped-name hint with the plain text `Close (Start + B)`. The shortcut requires both buttons held and at least one new mapped press. `build_check.bat` is green (`BUILD+SELFCHECK OK`, `ALL NET SELF-CHECKS PASSED`). Removed the now-unused controller-deck lookup after simplifying the label.
- Fix: Start + B controller shortcut is implemented with the plain Close label. Runtime verification through `classic_pair.bat` is still required.

## Stats implementation order

1. Trace the existing hit counters, elimination order, race clock, and result payload before choosing the smallest data path.
2. Add hit count and host-authoritative time-alive data without changing the adaptive portrait layout unnecessarily.
3. Render the stats on each result card, run `build_check.bat`, update this plan, and verify through `classic_pair.bat` when possible.

## Investigation order

1. Verify the current source and diff for the result board and remaining-player menu.
2. Trace the BattleOver -> result-board -> lobby/main-menu activation path and identify any gate that prevents the board from appearing.
3. Check whether the stock N64 Battle ranking menu and portrait assets are present and distinguish their presence from netplay activation.
4. Run only the smallest relevant check/build after understanding the cause, update this plan, and report the result honestly.

## Next step

None for this report. Runtime evidence confirms the custom result board opens; a visible ranks-5–8 menu requires a Battle with more than 4 result participants. The stock N64 Battle ranking menu remains offline/stock-only and is not activated for netplay.
