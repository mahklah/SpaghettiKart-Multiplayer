# Bugfix: client disconnect, results duration, and netplay cleanup

## Complaints (verbatim, owner order 2026-12-21)

1. "the game just crashed as the client left (clicked x, not leave). is that normal?"
2. "have a slider that shows how long the end of the match results are shown until next game"
3. "the whole --classic param is obsolete now. remove all the classic in the name."

## Bug 1: client window close crashes the game

- Status: fixed, build green, runtime verification pending
- Expected: closing the client game window should not crash the remaining host.
- Actual: the host crashed after the client clicked the window close button instead of using Leave.
- Cause: the disconnect path marks the departed player's modded name tag for deletion. [`CleanActors()`](src/engine/GarbageCollector.cpp:13) erased that actor from the deque, shifting later numeric actor indices. The CPU banana strategy retained its old index and [`CM_GetActor()`](src/port/Game.cpp:775) then threw because the index was out of range.
- Attempts:
  1. Traced the quit button in [`Menu.cpp`](src/port/ui/Menu.cpp:674) to [`WindowIsRunning()`](src/port/Game.cpp:1314) and the shutdown sequence in [`Game.cpp`](src/port/Game.cpp:1317). The loop exits without an explicit session Leave; no code changed and no crash cause confirmed.
  2. Compared [`NetSession::HandleBye()`](src/engine/network/NetSession.cpp:1968) with the abrupt [`PeerDisconnected`](src/engine/network/NetSession.cpp:985) path and inspected [`TcpTransport::IoLoop()`](src/engine/network/TcpTransport.cpp:285). Both host paths clear the departed slot; the voluntary path additionally sends Bye. No crash cause or fix confirmed from source alone.
  3. Searched the workspace for crash/exception log files > no runtime crash log found; the netplay instance directories were not present in the visible file listing. Source inspection has not established which process crashed.
  4. Located the documented host log in [`netplay/host/logs/Spaghetti Kart.log`](netplay/host/logs/Spaghetti%20Kart.log). Its final entries show `Peer 1 disconnected` and `A player left`, followed by exception `0xe06d7363` from `_CxxThrowException` > `CM_GetActor` ([`Game.cpp`](src/port/Game.cpp:780)) > `cpu_use_item_strategy` ([`code_80005FD0.c`](src/code_80005FD0.c:7226)). Reopened the investigation with concrete stack evidence; no code changed.
  5. Inspected the exception path: `CPU_STRATEGY_HOLD_BANANA` calls `GET_ACTOR(cpuStrategy->actorIndex)` at [`code_80005FD0.c`](src/code_80005FD0.c:7224), while [`CM_GetActor()`](src/port/Game.cpp:775) throws for an index outside the current vector. The saved index is therefore stale/out of range; the disconnect itself is not the throwing operation.
  6. Traced the disconnect name-tag cleanup to [`CleanActors()`](src/engine/GarbageCollector.cpp:13): erasing a modded actor shifts every subsequent index in the deque. No further source changes were needed before applying the shared fix.
- Fix: [`CleanActors()`](src/engine/GarbageCollector.cpp:13) replaces deleted modded actors with inert placeholders instead of erasing them, preserving numeric actor indices for C gameplay callers. [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. Runtime verification through the two-instance launcher is still required.
- Remaining lifecycle caveat: [`add_actor_to_empty_slot()`](src/racing/actors.c:1323) currently always appends new actors instead of reusing inert slots, so placeholders do not prevent later index growth. This does not recreate index shifting, but actor-slot reuse remains unfinished and needs a follow-up lifecycle fix.

## Request 2: results-screen duration slider

- Status: implemented, build green, in-game verification pending
- Expected: a slider controls how long end-of-match results remain visible before the next game.
- Actual: the Grand Prix intermission is fixed at 10 seconds in [`NetSession.cpp`](src/engine/network/NetSession.cpp:54).
- Findings: the host advances [`AdvanceGpRace()`](src/engine/network/NetSession.cpp:1706) when `mGpNextRaceMs` expires. Clients do not advance the intermission, so no protocol change is needed. [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:807) already provides the compact host-slider and CVar-save pattern.
- Attempts:
  1. Traced [`kGpIntermissionMs`](src/engine/network/NetSession.cpp:54) through both host intermission assignments and the host-only [`NetSession::Tick()`](src/engine/network/NetSession.cpp:819) advance path; confirmed clients do not advance the next race and no wire field is required.
- Fix: added `kGpDefaultResultSeconds`, `mGpResultSeconds`, [`NetSession::GpResultSeconds()`](src/engine/network/NetSession.h:168), and [`NetSession::SetGpResultSeconds()`](src/engine/network/NetSession.h:169). [`NetSession::HostGame()`](src/engine/network/NetSession.cpp:72) restores `gMultiplayer.ResultSeconds` with a 10-second default and 1–60 second validation. Both intermission assignments use the setting, and the host-only compact slider in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:805) saves it. [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. In-game timing and persistence verification remains pending.

## Request 3: remove obsolete parameter and naming

- Status: implemented, build green, runtime verification pending
- Expected: the obsolete parameter and related naming are removed from the active launch flow.
- Actual: [`Game.cpp`](src/port/Game.cpp:1133) accepted the obsolete flag as a no-op, and the launchers used related filenames, labels, and comments.
- Cause: the previous cleanup intentionally retained a compatibility no-op and related filenames; the owner now requires the obsolete terminology removed completely from active launch tooling.
- Findings: [`plans/remove-client-server.md`](plans/remove-client-server.md:9) documents the earlier compatibility decision. Historical design documents were not rewritten; active launchers and their documentation were renamed.
- Attempts:
  1. Removed the no-op flag branch from [`ApplyNetLaunchArgs()`](src/port/Game.cpp:1090), renamed [`NetSession::BumpClassicPeer()`](src/engine/network/NetPuppet.cpp:673) to `BumpPeerSessionActive`, and replaced remaining active netplay terminology.
  2. Renamed the launchers to [`host.bat`](netplay/host.bat), [`client.bat`](netplay/client.bat), and [`pair.bat`](netplay/pair.bat), updated [`netplay/README.txt`](netplay/README.txt) and active plan links, and verified no matching references remain in active source or launch tooling.
- Fix: the obsolete flag and active classic terminology are removed; launchers use neutral host/client/pair names. [`build_check.bat`](build_check.bat) passed again with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. A two-instance launch test is still required.

## Tasks

- [x] 1. Investigate and fix the client window-close crash; run build checks and record the result.
- [x] 2. Add the results-screen duration slider; run build checks and record the result.
- [x] 3. Remove the obsolete parameter and naming; run build checks and record the result.

## Next step

Review the complete diff and run the two-instance launch test. Bug 1, Request 2, and Request 3 still need runtime verification; the actor-slot reuse caveat needs a separate lifecycle follow-up. Changes remain uncommitted for owner review.

## Open questions / blockers

- Bug 1 still needs runtime confirmation; the existing host log showed the exception and the new build only verifies compilation/self-checks.
- No commits will be created; changes remain uncommitted for owner review.

## New reports (2026-12-21)

### Report 1: track result disappears automatically

- Status: fixed, build green, in-game verified by owner
- **Complaint (verbatim):** "the track result only showed for a short time and then disappeared without any button press or click."
- **Expected:** the track result remains visible until the player explicitly dismisses it or advances through the configured result flow.
- **Actual:** the track result disappears after a short time without a button press or click.
- **Cause:** [`DrawBattleBoard()`](src/port/ui/NetOverlay.cpp:655) hid the Grand Prix track result after a hardcoded 10 seconds, independently of the configured results duration and before the next race started.
- **Attempts:**
  1. Traced the overlay and host intermission paths > found the hardcoded overlay timeout > removed it so only explicit Close or the next race hides the result.
- **Fix:** [`DrawBattleBoard()`](src/port/ui/NetOverlay.cpp:679) no longer hides the track result after 10 seconds. It remains until the player closes it or the host advances to the next race. [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. In-game verification remains pending.

### UI request: enlarge race-result rank numbers

- Status: implemented, build green, visual verification pending
- **Complaint (verbatim):** "all good, the race result is fine now. can you increase the size of the number? like 1-4 is way to small"
- **Expected:** the result positions 1–4 are easier to read without changing the result visibility flow.
- **Actual:** the rank numbers are drawn at the same base size as the other result-board text and appear too small.
- **Findings:** [`DrawBattleBoard()`](src/port/ui/NetOverlay.cpp:655) draws each `row.rank` with `fs` at the bottom of the result portrait; the name and statistics use separate sizes. Only the rank text and its vertical offset need to change.
- **Fix:** [`DrawBattleBoard()`](src/port/ui/NetOverlay.cpp:655) now draws rank numbers at 1.5× the base result font size and uses the enlarged line height for bottom alignment inside each portrait. Result visibility timing and the other result text are unchanged. [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; visual verification remains pending.

### Report 3: alive time stays 00:00 for every player

- Status: implemented, build green, runtime verification pending
- **Complaint (verbatim):** "the alive time stays 00:00 for every player"
- **Expected:** each player’s alive time appears in the result board and advances according to the match timeline.
- **Actual:** every player’s alive time remains `00:00`.
- **Cause:** [`NetPuppet::TickBattle()`](src/engine/network/NetPuppet.cpp:1856) zero-initializes the result payload and never copies the collected alive-time array into it, so every slot is sent as zero.
- **Attempts:**
  1. Traced the result display and capture path > found that `sBattleAliveCentiseconds` is updated but never copied into `BattleOverPayload.aliveCentiseconds`; the payload remains zero-filled.
  2. Added the per-slot copy into `BattleOverPayload.aliveCentiseconds` in [`NetPuppet::TickBattle()`](src/engine/network/NetPuppet.cpp:1973). [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. Runtime verification is still required, including confirming that `gCourseTimer` advances during Battle.
- **Fix:** [`NetPuppet::TickBattle()`](src/engine/network/NetPuppet.cpp:1973) now copies `sBattleAliveCentiseconds[slot]` into `result.aliveCentiseconds[slot]` before sending the result. Build is green; in-game verification remains pending.

### Report 4: next-track countdown and readable rank badges

- Status: implemented, build green, visual/runtime verification pending
- **Complaints (verbatim, owner order 2026-12-21):**
  1. "at the end of the race, show a countdown of when the next track starts."
  2. "the ranks are still to small and barely visible, since they are only white, they need a nicer color with border. comeone, you know how mario kart rank numbers look like."
- **Expected:** the results screen shows how long until the next track starts, and rank numbers are large, colorful, outlined badges.
- **Actual:** the results screen has no next-track countdown; its rank numbers are white text at 1.5× the base font and remain hard to read.
- **Cause:** the countdown is not drawn; the rank styling is plain white text rather than a badge with a border.
- **Key findings:** [`NetSession::HostFinishGpRace()`](src/engine/network/NetSession.cpp:1597) sets the host-only `mGpNextRaceMs` deadline, while [`NetSession::HandleResult()`](src/engine/network/NetSession.cpp:1696) puts clients into the same intermission without receiving that deadline. [`ResultPayload`](src/engine/network/NetProtocol.h:688) is the existing result and replay packet, so it carries the remaining countdown value. [`DrawBattleBoard()`](src/port/ui/NetOverlay.cpp:655) owns the result layout and rank styling.
- **Attempts:**
  1. Replicated the configured result duration in [`GpStartPayload`](src/engine/network/NetProtocol.h:739), then found that this restarts a full countdown for late joiners. Replaced that approach with `nextRaceSeconds` in [`ResultPayload`](src/engine/network/NetProtocol.h:688), refreshed on replay.
  2. Added the countdown header and gold/silver/bronze outlined rank text in [`DrawBattleBoard()`](src/port/ui/NetOverlay.cpp:655), plus a round-trip assertion in [`TestGrandPrixRoundTrips()`](tests/net_selfcheck.cpp:649). [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; visual/runtime verification remains pending.
- **Fix:** [`NetSession`](src/engine/network/NetSession.cpp:1597) now sends the remaining next-track seconds in normal and replayed results; [`DrawBattleBoard()`](src/port/ui/NetOverlay.cpp:655) shows the countdown and larger colored outlined rank numbers. Build is green; not yet marked fixed pending in-game verification.

### Report 5: host character remains after leave and rehost

- Status: open; automatic Mario reset differs from the ranking label
- **Complaint (verbatim):** "weird bug, if i choose bowser as host, leave game and then host a new game, it does not fully reset it seems. also i turn to mario but the ranking box on the side still thinks i'm bowser"
- **Expected:** leaving and hosting a new game resets the previous host state, and selecting Mario updates the side ranking box immediately.
- **Actual:** after leaving with Bowser and hosting again, some previous state remains; changing to Mario leaves the ranking box labeled Bowser.
- **Clarification (verbatim):** "i did not select mario at all, i was bowser before and started a new grandprix and was automatically mario"
- **Retest (verbatim):** "just did a retest:
i'm host as bowser
i leave the grandprix
i host new game
im now mario but in ranking box i'm still bowser"
- **Key findings:** [`NetSession::HostGame()`](src/engine/network/NetSession.cpp:72) clears the roster but does not initialize its character there; [`DrawSessionWidgets()`](src/port/ui/MultiplayerWindow.cpp:417) restores the saved character in the lobby. [`DrawCharacterPicker()`](src/port/ui/MultiplayerWindow.cpp:338) calls [`NetSession::SetCharacter()`](src/engine/network/NetSession.cpp:238) and saves the preference, but does not update engine player state. [`CollectRows()`](src/port/ui/NetOverlay.cpp:1282) takes the displayed character from `gPlayers[pid].characterId`, while [`NetPuppet::OnRaceStart()`](src/engine/network/NetPuppet.cpp:2141) copies roster characters into `gCharacterSelections` and spawning copies those into `gPlayers[].characterId`. **Concrete defect:** [`gCharacterSelections`](src/menus.c:68) is declared with four entries, while [`kMaxPlayers`](src/engine/network/NetProtocol.h:71) is eight and [`NetPuppet::OnRaceStart()`](src/engine/network/NetPuppet.cpp:2388) writes eight entries. This is an out-of-bounds write and can corrupt unrelated engine state during leave/rehost and race start. **Retest clarification:** Mario appears automatically in the new Grand Prix; Bowser remains only in the ranking display. The original renderer [`func_80050320()`](src/render_objects.c:2929) and its cached `gGPCurrentRaceCharacterIdByRank` must be checked alongside the custom overlay.
- **Attempts:**
  1. Traced host setup, picker, ranking overlay, and engine character writes > found separate roster and engine character state; no source change yet. Confirm whether the stale label is lobby-only or persists into a newly spawned race before editing.
  2. Confirmed that [`gCharacterSelections`](src/menus.c:68) had four entries while netplay and [`NUM_PLAYERS`](include/defines.h:139) require eight. Changed the shared declaration to `gCharacterSelections[NUM_PLAYERS]`; [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. This fixes the out-of-bounds writes, but the separate stale ranking-label path still needs verification.
  3. Changed [`CollectRows()`](src/port/ui/NetOverlay.cpp:1282) to use the authoritative roster character for occupied human rows, with engine state only as the CPU fallback. [`build_check.bat`](build_check.bat) passed again with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  4. Owner retested after both changes > hosted as Bowser, left Grand Prix, hosted again as Mario > side ranking box still says Bowser. The previous fixes did not resolve the reported retest.
  5. Found separate character stores: the original menu writes [`gCharacterSelections[0]`](src/menus.c:1742), while the host restore reads saved `gMultiplayer.Character` in [`DrawSessionWidgets()`](src/port/ui/MultiplayerWindow.cpp:547). The host config currently contains `Character: 7` (Bowser). No further source edit was made; this needs confirmation of which selection UI produced Mario.
  6. Found another stale-display path in [`func_8005C980()`](src/code_80057C60.c:2259): `gGPCurrentRaceCharacterIdByRank` is refreshed only when `D_80165590 == 0`, allowing a previous character to remain in the original ranking cache. Changed that condition to refresh every frame during netplay. [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; runtime retest is still required.
- **Fix:** partial fixes applied and built: [`gCharacterSelections`](src/menus.c:68) now uses [`NUM_PLAYERS`](include/defines.h:139), [`CollectRows()`](src/port/ui/NetOverlay.cpp:1282) uses roster character for human rows, and [`func_8005C980()`](src/code_80057C60.c:2259) refreshes the original ranking cache during netplay. Build is green; runtime verification of the automatic Mario/reset mismatch is still required.
- **Fix:** [`gCharacterSelections`](src/menus.c:68) now uses [`NUM_PLAYERS`](include/defines.h:139), eliminating the four-entry out-of-bounds writes. [`CollectRows()`](src/port/ui/NetOverlay.cpp:1282) now displays the current roster character instead of stale engine state for human rows. Build is green; in-game leave/rehost and ranking-label verification remains pending.

### Report 6: live balloon ranking and host character reset diagnostics

- Status: fixed, build green, owner retest passed
- **Complaint (verbatim):** "it is still the same, please add debug information to tackle that problem. i don't understand why mario is auto-selected after leaving and starting again as host, it should remember my last selection. also the live ranking with the ballons on the left should update my player at least."
- **Expected:** the host remembers the last selected character across leave/rehost, diagnostics show which character state is being restored and displayed, and the left live balloon ranking updates the host player identity.
- **Actual:** the ranking label still shows Bowser after the new Grand Prix starts as Mario, and the live balloon ranking does not reliably update the player.
- **Cause:** two confirmed state-management defects. [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:904) caches `pl.characterId` on first sighting and never refreshes it from the roster. [`DrawSessionWidgets()`](src/port/ui/MultiplayerWindow.cpp:532) restores the saved character only when its role latch changes, but the latch is not updated in the offline branch, so Host -> Offline -> Host can leave it latched and skip restoration; [`NetSession::HostGame()`](src/engine/network/NetSession.cpp:72) also clears slot 0 to the default character without restoring the saved value.
- **Attempts:**
  1. Traced the live balloon-row cache and host restore path > confirmed first-sight character caching and a role-latch/restore gap; no source edit yet.
  2. Updated [`NetSession::HostGame()`](src/engine/network/NetSession.cpp:72) to restore the saved character into slot 0 and log it with [`NetBattleLog()`](src/engine/network/NetPuppet.cpp:726).
  3. Updated [`DrawSessionWidgets()`](src/port/ui/MultiplayerWindow.cpp:532) to reset its restore latch while offline and log the restored lobby character.
  4. Updated [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:904) to use the current roster character for occupied rows and log first sighting values once.
  5. Updated [`player_select_menu_act()`](src/menus.c:1564) to save the original menu’s character preference only when it changes. [`build_check.bat`](build_check.bat) passed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; runtime retest is still required.
- **Fix:** host restore, original-menu preference persistence, and live balloon-row identity now use the saved/current character state. Opt-in diagnostics are available through the existing `gNetBattleDebug` setting. The owner’s latest retest passed; countdown, enlarged rank styling, and alive-time runtime verification remain pending.

### Report 7: ranking list keeps stale identities after a new Grand Prix

- Status: implemented; build green, in-game retest pending
- **Complaint (verbatim):** "after a grandprix, i started a new one, and i was bowser and another player was bowser in the ranking box to the left. i bumped into mario and then bowser in the box lost a balloon. why we still have these problems? can't we reset this list after hosting a new game?"
- **Expected:** starting a new Grand Prix after hosting resets the left ranking list to the current race’s participants and character identities, without stale Bowser entries or balloon-state carryover.
- **Actual:** after starting a new Grand Prix, the host and another player are both shown as Bowser in the left ranking box. Bumping Mario then Bowser in the box causes a balloon loss, indicating stale or incorrectly mapped ranking state.
- **Cause:** confirmed stale balloon-count carryover in [`clear_all_player_balloons()`](src/code_80057C60.c:5884), plus a live-board cache that can bind old karts to a new `StartSeq` before spawn. Duplicate Bowser assignment is not confirmed.
- **Attempts:**
  1. Read the latest host/client logs and the host/leave/race-start paths > client2 log shows `p0 balloons=-1` and `p7 balloons=0` during a later `mode=2` race, so battle balloon state is surviving into a new race. No source change yet; inspect spawn initialization and hit handling next.
  2. Confirmed [`clear_all_player_balloons()`](src/code_80057C60.c:5878) resets only the three status entries and never resets `gPlayerBalloonCount`; [`SnapshotKart()`](src/engine/network/NetPuppet.cpp:874) then replicates that stale count. This is a shared reset defect, not merely a ranking display issue.
  3. Traced the original ranking update in [`func_8005C980()`](src/code_80057C60.c:2259): `D_8018CF28[temp_v1] = &gPlayerOne[sp0]` runs before `sp0` is assigned from [`gGPCurrentRacePlayerIdByRank`](src/code_80057C60.c:2283), so it writes a stale player pointer. The initialization in [`code_8006E9C0.c`](src/code_8006E9C0.c:456) assigns player pointers by player ID, confirming the intended mapping.
  4. Checked historical source and available readers > the pointer array semantics are not established by current C callers; the proposed edit was speculative and was reverted. No ranking-pointer change retained.
  5. Log timeline confirms [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:904) runs after `StartSeq` changes but before [`NetPuppet::OnRaceStart()`](src/engine/network/NetPuppet.cpp:2142) and before the new karts spawn. It resets `sBattlePart` and immediately caches old `PLAYER_EXISTS` rows with the new race ID. The host log shows `rosterCharacter=7`, `engineCharacter=6`, and `rowCharacter=7` immediately before `OnRaceStart`.
  6. Confirmed the overlay’s old-field cache can occur before `OnRaceStart`; the engine’s race-state boundary is `RACE_INIT` after `setup_race()` spawns the new grid. No live-list edit was retained.
  7. Ran [`build_check.bat`](build_check.bat) after the balloon reset > `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; no in-game verification was performed. Stopped further source edits because the duplicate Bowser entries and the exact left-hand renderer are not established by the current evidence.
  7. Ran [`build_check.bat`](build_check.bat) after the balloon reset > `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; no in-game verification was performed.
  8. Owner clarified the affected display: "The custom netplay overlay: rows with character names, player names/CPU labels, and balloon counts." This is [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:904), not the original N64 portrait HUD. Its `StartSeq` reset and first-sighting cache remain the relevant path.
  9. Owner confirmed the custom overlay. Traced the actual ordering: `StartSeq` changes and the GUI can draw before `OnRaceStart()` and `setup_race()` spawn the new grid. A spawn-ready sequence is the reliable boundary; `RACE_*` states alone can still contain the old field.
  10. Added the spawn-ready sequence and first-sighting diagnostics, corrected cache initialization, and ran [`build_check.bat`](build_check.bat) > `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. No in-game verification was performed.
- **Fix:** [`clear_all_player_balloons()`](src/code_80057C60.c:5878) resets `gPlayerBalloonCount`. [`NetplayGridSpawnSeq()`](src/spawn_players.h:12) increments after each netplay grid spawn, and [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:907) now waits for that new spawn before caching participants. First-sighting diagnostics include PID, slot, roster/engine/row character, race state, `StartSeq`, and spawn sequence. Build is green; in-game retest is pending.
- **Next evidence needed:** runtime retest of Battle -> new Grand Prix, checking that no old rows appear during track loading and that the new overlay rows use the new roster characters.

### Report 2: client kart is labeled CPU after elimination

- Status: closed — not reproducible; no fix applied
- **Complaint (verbatim):** "when the client LUIGI died and turned into a bomb, he became a "CPU" in the leaderboard (although was still controlled by the client)"
- **Expected:** a client-controlled kart keeps its player identity and name in the leaderboard after elimination and bomb transition.
- **Actual:** the client-controlled LUIGI kart is labeled "CPU" in the leaderboard after dying and turning into a bomb.
- **Cause:** unknown. The proposed live-board cache/puppet-mask explanation is not confirmed for the reported normal-join reproduction.
- **Attempts:**
  1. Inspected [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:876), [`CollectRows()`](src/port/ui/NetOverlay.cpp:1254), [`BattleResultRows()`](src/port/ui/NetOverlay.cpp:542), and [`NetSession::HandleLobby()`](src/engine/network/NetSession.cpp:1250). The live board caches participant identity on first sighting; the other paths classify rows from roster `used`/name and puppet state. No elimination-specific roster reset was found, but the player-ID/puppet transition has not yet been traced. No code changed.
  2. Traced [`PlayerIdForSlot()`](src/engine/network/NetPuppet.cpp:628), [`BeginBattleGhostTransition()`](src/engine/network/NetPuppet.cpp:1376), [`CompleteBattleGhostTransition()`](src/engine/network/NetPuppet.cpp:1413), [`DrainBattleGhost()`](src/engine/network/NetPuppet.cpp:1459), and [`UpdatePuppets()`](src/engine/network/NetPuppet.cpp:2624). The local kart remains player ID 0; bomb/ghost completion changes only battle flags. Puppet state is cleared by disconnect hand-back, not by elimination. No code changed; roster publication is the next check.
  3. Inspected [`SendLobbySnapshot()`](src/engine/network/NetSession.cpp:1988) and all `mSlots[*].used` writes in [`NetSession.cpp`](src/engine/network/NetSession.cpp). Snapshots copy the existing occupancy bits; the writes are join, leave, bye, and disconnect paths. No elimination path clears the client slot, so the roster alone does not explain the CPU label. No code changed.
  4. Checked the live-board cache and start-sequence paths: [`sBattlePart`](src/port/ui/NetOverlay.cpp:866) resets only when [`NetSession::StartSeq()`](src/engine/network/NetSession.h:291) changes, and [`HandleStart()`](src/engine/network/NetSession.cpp:1288) increments it only for a newly armed race. Audited the CPU-label sites; the remaining suspects are balloon-state application and battle result slot mapping, not a cache reset during elimination. No code changed.
  5. Read [`update_player_battle_status()`](src/racing/race_logic.c:96), [`NetApplyRemoteBalloonState()`](src/code_80057C60.c:5918), [`SnapshotKart()`](src/engine/network/NetPuppet.cpp:804), and the CPU-label search. Elimination sets `PLAYER_CINEMATIC_MODE`, while remote balloon mirroring changes only balloon state; neither writes `PLAYER_CPU` or roster occupancy. No code changed; inspect the current diff and the exact row/slot path next.
  6. Compared the current diff for [`NetOverlay.cpp`](src/port/ui/NetOverlay.cpp), [`NetPuppet.cpp`](src/engine/network/NetPuppet.cpp), [`NetSession.cpp`](src/engine/network/NetSession.cpp), and [`NetSession.h`](src/engine/network/NetSession.h): no ownership change is present in the uncommitted diff. Inspected [`SlotForPlayerId()`](src/engine/network/NetPuppet.cpp:1087), the floating tag path in [`UpdatePuppets()`](src/engine/network/NetPuppet.cpp:3279), and all writes to `PLAYER_CPU`; the only elimination-related flag write is not a CPU assignment. No code changed; use targeted history/blame to find when the live or result row ownership rule changed.
  7. Git blame attributes [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:876) and its roster/puppet ownership condition to commit `39fc6eae6` (`BATTUL V1`, 2026-12-20); [`BattleResultRows()`](src/port/ui/NetOverlay.cpp:542) uses roster occupancy at lines 609–616, with later edits in `4fa06702c` and `a90ad2e1e4`. No code changed; inspect the initial implementation and result ordering for a slot-mapping mismatch.
  8. Checked [`LobbySlot`](src/engine/network/NetProtocol.h:479) serialization, [`HandleWelcome()`](src/engine/network/NetSession.cpp:1214), [`HandleLobby()`](src/engine/network/NetSession.cpp:1250), and the race heartbeat in [`NetSession::Tick()`](src/engine/network/NetSession.cpp:809). The wire fields and client roster copy are symmetric; drivers do not receive periodic lobby heartbeats during a race. A targeted Git pipeline command failed because Windows `findstr` parsed its arguments incorrectly; no source changed. Next check the battle-over handoff and whether the report concerns the live board or final results.
  9. Owner clarification: the incorrect label appeared in the live battle balloon leaderboard on the host, not the final results board or the client. Resume only [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:876) and its host-side participant cache/mapping; do not investigate the final-results path.
  10. Rechecked the proposed host-only cause: [`UpdatePuppets()`](src/engine/network/NetPuppet.cpp:2682) sets the puppet mask before the `PLAYER_EXISTS` early-out, and the host log shows a normal pre-race join rather than a mid-race takeover. The ordering risk is therefore not confirmed for this reproduction. Corrected the premature fixed/fix wording; no source edit was made.
  11. Traced the slot bijection and frame ordering: [`PlayerIdForSlot()`](src/engine/network/NetPuppet.cpp:628) and the live-board inverse mapping agree for ordinary host/client slots. [`NetPuppet::OnRaceStart()`](src/engine/network/NetPuppet.cpp:2141) clears `sPuppetMask`, while [`push_frame()`](src/port/Game.cpp:1022) runs the engine iteration before [`NetPuppet::Tick()`](src/engine/network/NetPuppet.cpp:1130). The first overlay pass after a race arm can therefore observe a remote kart with mask bit 0; because [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:876) caches `human` only on first sighting, that pass can latch CPU. This is a concrete ordering candidate, but still needs confirmation against the reported timeline before editing.
  12. Traced the live-row inputs and callbacks: [`spawn_players_netplay_battle()`](src/spawn_players.c:775) initially spawns every non-local row as `PLAYER_CPU`; [`NetPuppet::UpdatePuppets()`](src/engine/network/NetPuppet.cpp:2624) clears `PLAYER_CPU | PLAYER_HUMAN` and sets the puppet bit before its existence early-out. [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:876) caches `human` and `name` only on first `PLAYER_EXISTS` sighting, while [`CollectRows()`](src/port/ui/NetOverlay.cpp:1254) recomputes them each draw using the same puppet/roster predicate. [`NetPuppet::Tick()`](src/engine/network/NetPuppet.cpp:1130) can call `OnRaceStart()` and then `UpdatePuppets()` in one invocation, and [`push_frame()`](src/port/Game.cpp:1022) runs the engine iteration before the puppet tick. The GUI draw is entered through [`Fast3dWindow::DrawAndRunGraphicsCommands()`](libultraship/src/fast/Fast3dWindow.cpp:196) > [`Gui::StartDraw()`](libultraship/src/ship/window/gui/Gui.cpp:317), but the exact interleaving with `thread5_iteration()`/`ProcessGfxCommands()` is not yet established. No source edit; confirm the first-draw ordering or capture the cache values before changing the predicate.
  13. Rechecked the cache semantics and the mid-race path: [`NetSession::HandleTakeover()`](src/engine/network/NetSession.cpp:718) changes a slot from host-owned filler to client-owned without changing the host's `StartSeq`, while [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:876) caches `human`/`name` only on first existence and never refreshes them. This can retain a CPU identity after takeover, but the supplied host log shows a normal pre-race join and no takeover, so it is a code-confirmed risk rather than the reported cause. A full type-mutation audit found only spawn, puppet takeover, ghost completion, offline detonation, and disconnect hand-back; no elimination-specific roster reset was found. No source edit.
  14. Source/history review is now inconclusive after 14 investigation attempts. The next useful evidence is a targeted host cache log (first sighting and elimination: pid, slot, roster used/name, puppet mask, cached human) or confirmation that the client was a spectator taking over a live kart. Do not change the predicate based on the current evidence alone.
  15. Loop guard: repeated source-only hypotheses did not establish the reported cache value or timeline. Stopped without another source edit, build, or speculative predicate change. The two concrete candidates are a stale first-sight cache and a mid-race takeover that changes roster ownership without changing `StartSeq`; the supplied normal-join log does not choose between them.
  16. Owner stopped the investigation because the error is no longer reproducible. Report 2 is closed as not reproducible; no further investigation, source edit, build, or runtime verification was performed.
- **Fix:** none applied yet. Verify the host live-board cache inputs at race start and elimination (mapped slot, roster `used`, roster `name`, puppet mask, and cached `human`) before changing [`DrawBattleLiveBox()`](src/port/ui/NetOverlay.cpp:876).

## Next step

Verify the next-track countdown on host and client, the outlined gold/silver/bronze rank badges, and nonzero alive times in-game. Report 2 remains closed as not reproducible. The countdown, rank styling, enlarged rank numbers, and alive-time payload fix are built; visual/runtime verification remains pending. Review all uncommitted changes before owner testing; no commits were created.
