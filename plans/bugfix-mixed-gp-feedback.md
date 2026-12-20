# Bugfix and follow-up: mixed Grand Prix feedback (2026-12-20)

## Work items

1. **Alphabetical map list with Battle tags** — feature request
   - **Complaint:** "sort the map list alphabetically but put a [battle] tag to the battle maps"
   - **Expected:** Map list sorted alphabetically, with `[battle]` shown on Battle maps.
   - **Actual:** Map list uses insertion order and does not show Battle tags.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** sort the selected Grand Prix map list alphabetically and tag Battle maps in both the picker and selected list, as requested.

2. **Battle timer only under one minute** — feature request
   - **Complaint:** "in battle maps, only show the timer of one minute is left"
   - **Expected:** Battle countdown is hidden until one minute or less remains.
   - **Actual:** Battle countdown is shown whenever the timer is active.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** show the Battle countdown only when the remaining time is 60000 ms or less.

3. **Per-track score screens and winner presentation** — feature request
   - **Complaint:** "i like a score screen after every track,  bring back the \"player wins\" and the nice graphics for battle mode aswell as for the other races. show the points also in the score screen tiles. but just for like 10 seconds and start the next match."
   - **Expected:** Every track ends with a score screen containing winner presentation and points; the next match starts after about 10 seconds.
   - **Actual:** The GP intermission is a short 6-second hold without the requested per-track score screen and points presentation.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** show portrait result tiles and points after every track, including Battle, and advance after 10 seconds. Reuse the existing winner banner and portrait renderer for both modes.
   - **Follow-up correction:** the first implementation reused the Battle result timestamp, which is zero for normal races and host Battle entries. The score screen now uses a session-owned result timestamp set when points are awarded, so it advances after 10 seconds on host and clients. A previous standalone Battle dismissal cannot suppress a new GP result.

4. **Versus hit feed** — feature request
   - **Complaint:** "streamline the hit feed from battle also to normal races (versus)"
   - **Expected:** The existing hit feed works in normal Versus races as well as Battle.
   - **Actual:** Hit feed reporting is restricted to Battle.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** reuse the hit-feed event for normal races, including puppet collisions. Battle counters, triggers, and balloon behavior remain Battle-only; Star/Boo immunity is checked on emit and receive. Rename the host control to Show hit feed.

5. **Own red shell hits self after a round** — bug
   - **Complaint:** "i was first and my own red shells hit me after a round i think"
   - **Clarifications:** "It happened during the same race, and it was a shell I fired." / "My kart actually spun out from my own shell."
   - **Expected:** A red shell fired by the player cannot spin out that same player during the same race.
   - **Actual:** The reporter was first and their own red shell caused a real spinout in the same race.
   - **Status:** fixed, untested in-game; build passed
   - **Attempts:**
      1. Inspected red-shell collision reporting and shared hit-feed path > owner is read from the actor, while self-hits are explicitly allowed; no fix applied yet. Cause and round-transition behavior still being investigated.
      2. Traced shell updates and item creation > shell updates use `shell->playerId`, but red/green/blue collision code uses `actor->rot[2]` as owner. Found that item creation sets `shell->playerId` but does not visibly set `actor->rot[2]`; checking structure layout and existing ownership documentation before attempting a fix.
      3. Confirmed the structure layouts and existing helper > `ShellActor::playerId` is at offset `0x14`; `OwnerPid()` already returns that field for shells and handles other item types. The vanilla collision path uses `actor->rot[2]`, which is the same offset and therefore the same owner field. This does not explain the self-hit; no ownership edit made.
      4. Checked red-shell targeting > after its delay, a non-Battle shell chooses behavior from `player->currentRank` and `gPlayerPositionLUT`. A stale rank/LUT across a GP hot-swap could target the owner itself. Checking race-start rank initialization next.
      5. Checked the throw flag > `0x1000` is also cleared by banana and fake-box state transitions. Clearing it when a shell launches is intentional item behavior, so changing that flag would be an unsafe fix. No code changed.
      6. Checked race-start state > `init_players()` initializes rank arrays but does not directly initialize `gPlayers[i].currentRank` or `gPlayerPositionLUT`. Red-shell targeting reads both after its delay. `OnRaceStart` also does not reset those two values. Checking the hot-swap/load path and rank update timing before choosing a fix.
      7. Reviewed the shell update and GP transition > red shells can choose `TRIPLE_GREEN_SHELL`, `GREEN_SHELL_HIT_A_RACER`, or `RED_SHELL_LOCK_ON` from `currentRank` and `gPlayerPositionLUT`, and can retain a target across a hot-swap. No single cause is confirmed; stopping here to avoid a speculative third fix attempt.
      8. Owner clarified: the shell hit happened during the same race, and it was the shell the reporter fired. The GP hot-swap theory is ruled out; next investigate same-race launch, target selection, and collision ownership.
      9. Owner confirmed a real spinout, not just a feed message > the bug is in gameplay collision, not only presentation. Next inspect the owner-collision guard for non-Battle races without changing Battle self-hit semantics.
      10. Rechecked the collision guard > the self-hit is accepted only when `temp_lo == actor owner id` AND `actor->flags & 0x1000` is set; collision then breaks early. The shell clears that flag after its throw delay, which means the owner guard is intentionally disabled once the shell is free. The next question is whether non-Battle shells should never self-hit even after that flag clears.
      11. Applied the non-Battle owner guard in `evaluate_collision_between_player_actor` > red-shell collisions now reject the owner before applying the high-tumble trigger in Versus/GP; Battle self-hit behavior is unchanged. Build and in-game verification pending.

## Next step

Items 1–5 are implemented. [`build_check.bat`](build_check.bat) passes after the latest edits. The red-shell owner guard, score-screen timer, and Versus feed still need in-game verification. Changed files are listed in the completion summary. Do not commit.

## Additional requests (2026-12-20)

1. **Close button on end score screen** — feature request
   - **Complaint:** "the end score screen should have a close button and not hold a button (either mouse or gamepad button) - we did that before in battle score screen."
   - **Expected:** End score screen has a close button and no hold-to-dismiss requirement for mouse or gamepad input.
   - **Actual:** Current GP result-screen dismissal uses hold/close behavior that does not match the previous Battle flow.
   - **Status:** implemented for per-track and finale screens, untested in-game; build passed
   - **Decision:** removed hold-to-dismiss from the Grand Prix finale and added a direct Close button plus the existing Start+B shortcut.
   - **Attempts:**
      1. Restored the GP intermission Close button and made dismissal respect `sDismissed`; removed the per-frame reset that made the close action ineffective > build passed. In-game verification is still pending.

2. **More result information** — feature request
   - **Complaint:** "add more information in the battle end screen, like how many hits you did, how many balloons you had left. in the normal races, show total and lap times."
   - **Expected:** Battle results show hits and remaining balloons; normal-race results show total and lap times.
   - **Actual:** Current result tiles do not provide the requested complete information.
   - **Status:** implemented for host and client result data, untested in-game; build passed
   - **Findings:** standalone Battle rows already read hits/balloons from NetSession. GP intermission rows currently take the GP branch and leave those fields at defaults, so GP Battle tiles show zero hits and -1 balloons. `ResultPayload` currently contains only `charOrder` and `gpRaceIndex`, so GP Battle statistics and per-character timing data are not available to clients. Normal-race tiles must not read `playerHUD` directly for remote/puppet karts; host-authoritative result data is required.
   - **Decision:** carry host-produced per-character total/lap times and per-slot Battle statistics in the existing GP Result payload, archive them per race in NetSession, and render those archived values. Bump the protocol version and extend the existing payload round-trip self-check.

3. **Experimental CC tag** — feature request
   - **Complaint:** "in the multiplayer menu, tag everything above 150cc as [experimental]"
   - **Expected:** Multiplayer menu tags settings above 150cc with `[experimental]`.
   - **Actual:** No experimental tag exists for CC values above 150.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** CC labels above 150 now append `[experimental]` in both host and guest labels.

4. **Red shell survives collisions** — bug
   ### Red shell survives collisions (2026-12-20): blocked
   - **Complaint:** "the thing with the red shell is another bug, it seems like if the red shell hits anything, like another green shell, it keeps going. it usually doesn't survive that long. revert the immunity of the shooter of the red shell, but make sure the red shell can break by obstacles."
   - **Expected:** Red shells break on impacts, including other green shells/obstacles, while the shooter's immunity behavior is restored as requested.
   - **Actual:** Red shells can continue after collisions; the previous non-Battle shooter-immunity guard was added in [`actors.c`](src/racing/actors.c), and collision destruction needs review.
   - **Cause:** unknown; the item-vs-item and terrain collision paths already call `destroy_destructable_actor` for moving red shells. Network replication may also recreate a replica from a delayed `Use` event, but this has not been confirmed as the reported symptom.
   - **Attempts:**
      1. Removed the non-Battle red-shell owner-immunity guard added in the previous task and restored the original player collision behavior > build passed. Actor-vs-actor destruction already calls `destroy_destructable_actor` for red shells in several states; the reported survival after a green-shell impact is not yet explained.
      2. Checked the current actor-vs-actor and red-shell destruction paths again > no code change made; the last edit was an unnecessary no-op and is not counted as a fix. The next step is to trace the exact actor state/flags and collision call path before editing.
      3. Traced actor-vs-actor collision, red-shell terrain destruction, and remote `Use`/consume replication > no confirmed root cause and no collision code change made. Next requires in-game actor state/flags at impact or a reproducible two-rig test; do not make another speculative destruction edit.

5. **Always-on hit feed** — feature request
   - **Complaint:** "the hit feed, just make it default, there doesn't need to be an option for that, everybody wants it all the time."
   - **Expected:** Hit feed is always on without an option.
   - **Actual:** Hit feed is controlled by `gMultiplayer.BattleHitFeed` and the multiplayer checkbox.
   - **Status:** implemented, untested in-game; build passed
   - **Decision:** hit announcements and the Battle hits column are unconditional. The unused toggle API was removed, and legacy protocol bytes remain only for wire compatibility and are ignored.

## Current tasks

### Result details

- [x] Extend GP result data and archive it per race.
- [x] Populate host timing and Battle statistics.
- [x] Render archived values in result tiles.
- [x] Replay finishers before the archived Result so late-join clients archive finish times, and ignore duplicate replayed Results.
- [x] Run build and self-checks; in-game verification remains pending.

### Red-shell collisions — abandoned

The owner could not reproduce the problem and asked to abandon it for now. No further red-shell collision work is planned. The shooter-immunity guard was reverted, and no collision-fix change was confirmed.

### Score-screen readability and controller close

- [x] Increase race-time and Battle-stat text size and place each statistic on its own line using the existing viewport scaling.
- [x] Label and support the direct Close control with mouse and configured Start or B bindings.
- [x] Abandon the red-shell investigation at owner request.
- [x] Use the existing controller mapping to accept **Start OR B** and show the respective physical button names on the close control.
- **Owner clarification:** "to close is START OR B - (show the buttons on the close button of the respective controller for example (B = STRG (keyboard) = X (xbox controller). i sure you can see that config somethwere"
- **Verification:** [`build_check.bat`](build_check.bat) passes with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK` after the mapped Start/B labels and OR-close behavior were added. In-game mapping and readability verification remains pending.

### Always-on hit feed and final verification

- [x] Make announcements and the hits column unconditional; remove the unused toggle API.
- [x] Keep legacy protocol fields for compatibility and ignore their values.
- [x] Run [`build_check.bat`](build_check.bat): `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.

## ~~Handoff — parked at owner request (2026-12-20)~~ Superseded by the latest owner requests

- **Current status:** score-screen layout, result details, experimental CC tags, and the always-on hit feed are implemented and build-verified. In-game verification remains pending.
- **Red shell:** abandoned at owner request; no further work is planned.
- **Git:** changes remain uncommitted for owner review.
