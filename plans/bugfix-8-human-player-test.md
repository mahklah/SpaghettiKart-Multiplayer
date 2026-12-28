# Plan: 8 human player test fixes and features

## Goal
Fix the reported multiplayer/name-tag/obstacle/flash/lap/Green Shell/font issues and implement the requested host item controls and kart roster expansion. Keep changes reviewable and validate each area with the project build/checks.

## Verbatim intake

```text
- name tags not always visible, especially if kart is directly in front of you
- often, the name tags are flickering, like on rainbow road, and they are far way, i actually want to see the name of the person in front of me.
- obstacles like snowman, chain-dog dont work (at least for host)
- flash has large delay, and does not hit everyone (even people who don't have star)
- show lap plus times (while gamging, to show who is behind you)
- 3 tripple green shells sometimes don't protect
- linux names are still garbled, maybe the font is missing? have an option to default to some "default" linux font.

- still to much flashes. as the host in multiplayer hosting menu, have a ultimate item allow list. and frequencey per kart and globally. make it a dynamic list like the map list, a ban/guard list. you can select the item and set its frequency (in seconds slider). also select after what rank is the likelyhood of getting that item. (we already settled that you shouldn't get a flash at rank 2/3/4 but more after 6.). 
- have more that 8 karts possible, make the character select like before, but allow multiple people to have the same kart, like have a Yoshi to be multiple times in the race with different colors.
```

## Bugs

### 1. Follower name tags hidden directly in front (2026-12-28): fixed in code, untested
- **Complaint (verbatim):** name tags not always visible, especially if kart is directly in front of you
- **Expected vs actual:** Expected: other players' names remain visible when their karts are close and directly ahead; actual: tags can fade or be occluded.
- **Cause:** [`AText::Draw()`](src/engine/actors/Text.cpp:246) treats the PC distance helper's scaled squared horizontal result as a linear distance and starts `FADE_OUT` below `Close` (350). Follower tags also draw before karts with depth testing active.
- **Attempts:**
  1. Read [`AText::Draw()`](src/engine/actors/Text.cpp:246), [`AText::DrawText3D()`](src/engine/actors/Text.cpp:430), [`is_within_render_distance()`](src/racing/math_util.c:1097), and the race draw sequence in [`render_screens()`](src/racing/skybox_and_splitscreen.c:640). Confirmed the close-distance fade and draw-order/depth risk; no code changed yet.
  2. Removed only the follower distance fade and ran [`build_check.bat`](build_check.bat): **Result:** build and all self-checks passed, but depth occlusion remained possible.
  3. Started a follower-only post-kart draw pass. **Result:** partially applied and not built; inspection found stationary text would be skipped and the new draw method was not yet implemented. Correction is required before this attempt can be evaluated.
- **Fix:** removed the follower close-distance fade and disabled depth testing while drawing follower tags in [`AText::Draw()`](src/engine/actors/Text.cpp:246) and [`AText::DrawText3D()`](src/engine/actors/Text.cpp:434). The incomplete deferred-pass experiment was fully reverted. Build and self-checks passed; runtime visual verification pending.

### 2. Follower name tags flicker or appear too far away (2026-12-28): fixed in code, untested
- **Complaint (verbatim):** often, the name tags are flickering, like on rainbow road, and they are far way, i actually want to see the name of the person in front of me.
- **Expected vs actual:** Expected: stable, readable names for nearby karts; actual: flickering and distant/small tags.
- **Cause:** The same incorrect distance fade crosses thresholds as kart positions change. The existing 3D scale also clamps nearby tags to 0.25x through [`AText::DrawText3D()`](src/engine/actors/Text.cpp:434).
- **Attempts:**
  1. Confirmed the distance helper returns scaled squared horizontal distance and ignores its far limit in [`is_within_render_distance()`](src/racing/math_util.c:1097).
  2. Removed the follower distance fade; [`build_check.bat`](build_check.bat) passed. Runtime flicker and scale verification remain pending.
- **Fix:** removed the follower distance fade, disabled depth testing for follower tags, raised netplay name anchors to 24 world units, and allowed the distance-proportional scale to keep names readable. [`build_check.bat`](build_check.bat) passed; runtime visual verification pending.

### 3. Host obstacles such as snowman and chain-dog do not work (2026-12-28): fixed in code, untested
- **Complaint (verbatim):** obstacles like snowman, chain-dog dont work (at least for host)
- **Expected vs actual:** Expected: these track obstacles work for the host in multiplayer; actual: they do not.
- **Cause:** Netplay forces the one-player HUD layout in [`NetPuppet::OnRaceStart()`](src/engine/network/NetPuppet.cpp:2380) and selects `VERSUS`. The one-player HUD switch in [`init_hud_one_player()`](src/code_8006E9C0.c:647) handles only Grand Prix and Time Trials, leaving [`D_8018D158`](src/code_8006E9C0.c:42) stale. Snowman and Chain Chomp collision loops use that value to iterate karts, so most of the netplay grid is excluded.
- **Attempts:**
  1. Traced [`OSnowman::Tick()`](src/engine/objects/Snowman.cpp:51) to [`func_80089B50()`](src/code_80086E70.c:1155), and [`OChainChomp::Tick()`](src/engine/objects/ChainChomp.cpp:43) to [`func_80089CBC()`](src/code_80086E70.c:1184). Both loops use `D_8018D158`; no code changed yet.
  2. Confirmed [`NetPuppet::OnRaceStart()`](src/engine/network/NetPuppet.cpp:2380) sets `SCREEN_MODE_1P`, `VERSUS`, and `gPlayerCount = 1`; the `VERSUS` value has no branch in the one-player HUD switch.
  3. Added a netplay-only override in [`init_hud()`](src/code_8006E9C0.c:37) to set the shared scan count to `NUM_PLAYERS` for every net race. **Result:** [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; runtime verification pending.
- **Fix:** set the shared obstacle collision scan count to the full netplay grid in [`init_hud()`](src/code_8006E9C0.c:37). Build checked; Snowman and Chain Chomp runtime verification pending.

### 4. Flash delay and incomplete multiplayer hits (2026-12-28): fixed in code, untested
- **Complaint (verbatim):** flash has large delay, and does not hit everyone (even people who don't have star)
- **Expected vs actual:** Expected: prompt flash strikes on every eligible kart, including non-Star karts; actual: delayed and incomplete hits.
- **Cause:** [`use_thunder_item()`](src/racing/actors_extended.c:922) and the replicated thunder handler both used a 180-tick countdown, explicitly creating the reported delay. The countdown release in [`check_player_use_item()`](src/racing/actors_extended.c:1002) only set a trigger on the kart owner, while remote puppets skip normal player physics; this made hit coverage dependent on a later trigger-processing path.
- **Attempts:**
  1. Traced local use, [`NetBroadcastThunder()`](src/engine/network/NetPuppet.cpp:302), event relay, replicated thunder handling, countdown release, and [`apply_triggers()`](src/player_controller.c:1127). Confirmed the 180-tick delay and owner-only trigger release; no code changed yet.
  2. Checked Star filtering in [`func_8002B5C0()`](src/player_controller.c:1184): Star removes hit triggers, so non-Star karts should be eligible once their trigger is processed.
  3. Replaced the countdown with [`strike_thunder_player()`](src/racing/actors_extended.c:905), which immediately strikes only locally owned, existing, non-Star/non-Boo karts. Local use and replicated events use the same helper; removed the countdown release and warning UI. **Result:** [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; multiplayer runtime verification pending.
- **Fix:** immediate owner-local strikes through the shared helper in [`actors_extended.c`](src/racing/actors_extended.c) and [`NetPuppet.cpp`](src/engine/network/NetPuppet.cpp). Build checked; runtime verification pending.

### 5. In-game lap and time standings (2026-12-28): implemented, untested
- **Complaint (verbatim):** show lap plus times (while gamging, to show who is behind you)
- **Expected vs actual:** Expected: during gameplay, show lap and time information so players can see who is behind them; actual: only result-screen times are documented.
- **Cause:** [`RankRow`](src/port/ui/NetOverlay.cpp:40) and the live ranking draw block contain rank, character, and name but no lap/time columns. `playerHUD` cannot be indexed by netplay player ID because it only has four entries; the engine's eight-kart `gTimePlayerLastTouchedFinishLine` array and `gLapCountByPlayerId` are the appropriate live sources.
- **Attempts:**
  1. Read [`CollectRows()`](src/port/ui/NetOverlay.cpp:1346), the live ranking draw block, [`func_8005D0FC()`](src/code_80057C60.c:2439), and the netplay finish capture in [`NetPuppet::TickGrandPrix()`](src/engine/network/NetPuppet.cpp:1730). Confirmed no live lap/time columns and the four-entry `playerHUD` limitation; no code changed yet.
  2. Added `L<completed>/<total>` and elapsed time columns to the normal live ranking in [`NetOverlay.cpp`](src/port/ui/NetOverlay.cpp), using `gLapCountByPlayerId` and `gTimePlayerLastTouchedFinishLine`. **Result:** [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; visual verification pending.
- **Fix:** live lap and elapsed-time columns in the in-game ranking overlay, using eight-kart engine timing data and no protocol change. Build checked; visual verification pending.

### 6. Triple Green Shell protection (2026-12-28): fixed in code, untested
- **Complaint (verbatim):** 3 tripple green shells sometimes don't protect
- **Expected vs actual:** Expected: all three orbiting Green Shells protect their owner consistently; actual: protection sometimes fails.
- **Cause:** player–actor collisions run in [`process_game_tick()`](src/main.c:666) before actor–actor collisions in [`update_course_actors()`](src/racing/actors.c:2558). An incoming shell can therefore tumble the kart before an orbiting triple Green Shell absorbs it.
- **Attempts:**
  1. Read the triple-shell owner-collision branch in [`actors.c`](src/racing/actors.c:2015), [`triple_shell_actor_collide_with_player()`](src/racing/actors_extended.c:37), child initialization in [`init_triple_shell()`](src/racing/actors_extended.c:595), and orbit update in [`update_actor_triple_shell()`](src/racing/actors_extended.c:336). No code changed yet.
  2. Confirmed child shells retain owner ID `0x14` and flag `0x1000` through [`actor_init()`](src/racing/actors.c:143), [`init_triple_shell()`](src/racing/actors_extended.c:595), and the orbit transition. The intermittent failure is not explained by a missing owner flag.
  3. Confirmed [`evaluate_collision_for_players_and_actors()`](src/racing/actors.c:2196) runs before [`evaluate_collision_for_destructible_actors()`](src/racing/actors.c:2252) in the current tick. **Result:** root cause identified; checking the safest ordering correction before editing.
  4. Moved [`evaluate_collision_for_destructible_actors()`](src/racing/actors.c:2252) ahead of the player–actor loop in [`evaluate_collision_for_players_and_actors()`](src/racing/actors.c:2196), and removed its later call from [`update_course_actors()`](src/racing/actors.c:2558). Actor updates and item-use handling remain in their existing order. **Result:** [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; multiplayer runtime verification pending.
- **Fix:** actor-vs-actor collisions now resolve before player-vs-actor hits, allowing an orbiting triple Green Shell to intercept an incoming shell before the kart tumbles. Build checked; runtime verification pending.

### 7. Garbled Linux names and default-font option (2026-12-28): fixed in code, untested
- **Complaint (verbatim):** linux names are still garbled, maybe the font is missing? have an option to default to some "default" linux font.
- **Expected vs actual:** Expected: selectable default Linux font fallback for names; actual: names remain garbled and no such option is documented.
- **Cause:** [`GameEngine::CreateFontWithSize()`](src/port/Engine.cpp:600) already falls back to ImGui’s default font when a custom font cannot load, but there is no user-selectable Linux default-font option. The requested fonts exist in `assets/fonts`; the loader requests `fonts/Inconsolata-Regular.ttf` and `fonts/Montserrat-Regular.ttf` through the resource manager.
- **Attempts:**
  1. Read the font initialization and loader in [`Engine.cpp`](src/port/Engine.cpp), the Graphics settings widgets in [`PortMenu.cpp`](src/port/ui/PortMenu.cpp), and packaged font directories. Confirmed the existing default-font path and missing option; no code changed yet.
  2. Added Linux-only `gLinuxDefaultFont` handling in [`Engine.cpp`](src/port/Engine.cpp:270) call sites and a reload-required Graphics checkbox in [`PortMenu.cpp`](src/port/ui/PortMenu.cpp:229). **Result:** [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`; Linux visual verification pending.
- **Fix:** optional Linux built-in default font through the existing ImGui fallback path. Build checked; Linux runtime verification pending.

## Owner feedback corrections (2026-12-28): open

1. "i dont get why there is 3 modes? it's either ban or limit the item. if its limited, show the options."
   - Expected: only Ban and Limit modes; Limit exposes its configuration, Ban does not show Limit-only options.
   - Attempt 1: changed the protocol to Limit = 1 / Ban = 2 and hid Limit-only controls for Ban. Build failed with C2044 because the Ban branch used `continue` outside a loop. Replaced it with an explicit Limit-only block. [`build_check.bat`](build_check.bat) then completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. Rank defaults and cooldown behavior are intentionally unchanged in this step.
   - **Status:** fixed in code; visual verification pending.
2. "important with the drop rate, (percentage by rank), is that it shows the actual current default values, since now its just 100% per default."
   - Expected: rank percentage controls initialize from the game's real default item-table weights, not 100% everywhere.
   - Attempt 1: added [`RandomItemTable::DropPercent()`](src/engine/RandomItemTable.h:19), computes the active human table's per-item share of total weight per rank, initializes new Limit rules from it, and labels each slider with its current default. Existing rolls and per-kart cooldowns are unchanged in this step.
   - **Build result:** [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`. Visual verification remains pending.
3. "the per kart cooldown should be optional and should apply to every kart, this would be unfair."
   - Expected: one optional per-kart cooldown setting shared equally by all karts, instead of independent per-slot values. **0 seconds = disabled; any value above 0 applies equally to every kart.**
   - Attempt 1: replaced independent UI sliders with one shared optional slider, restored the shared cooldown check in the owner-local roll, and normalized every wire slot to the same value. Existing wire layout is retained; slot 0 stores the shared setting. Self-checks cover shared values and clamping. Build verification is next.
   - **Build tooling update:** [`build_check.bat`](build_check.bat) now redirects the full build/self-check output to [`logs\build_check.log`](logs\build_check.log) and prints only `OK` or `FAILED` to the console. The quiet run printed `OK`; the log contains the complete build/self-check output, including `ALL NET SELF-CHECKS PASSED` and the TCP transport check.
4. "items should be default but if there is a rule it should be added to a list, similair like the track list"
   - Expected: items without a custom rule keep their default behavior; only customized items appear in a separate rule list with add/edit/remove actions, similar to the track list. Selecting an item must not implicitly create a rule.
   - **Status:** implemented in [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:386): default items remain unruled, **Add rule** opens an item picker, and existing rules have their own selectable list with removal. The quiet [`build_check.bat`](build_check.bat) run printed `OK`; full output is in [`logs\build_check.log`](logs\build_check.log). Visual verification remains pending.
5. "if we have percentage per rank, i dont think we need the first and least eligible rank"
   - Expected: remove the first/last eligible-rank controls. Each rank's percentage alone determines eligibility: **0% = never awarded at that rank; >0% = possible at that rank**.
   - **Status:** implemented: removed the range controls from [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:476), made [`ItemRuleApplies()`](src/engine/network/NetProtocol.h:1295) use only [`rankWeight`](src/engine/network/NetProtocol.h:541), and kept the existing wire fields for compatibility. The quiet [`build_check.bat`](build_check.bat) run printed `OK`; full output is in [`logs\build_check.log`](logs\build_check.log). Visual verification remains pending.

## Feature requests

### Host ultimate item allow/guard list and frequencies (2026-12-28): implemented in code, runtime verification pending
- As host in the multiplayer hosting menu, provide a dynamic allow/guard list like the map list.
- Select an item and configure its frequency with a seconds slider, per kart and globally.
- Configure rank-based likelihood; in particular, do not award flash at ranks 2/3/4 and award it more often after rank 6.
- Reduce excessive flashes while preserving host control.
- **Implementation decisions:**
  - Reuse [`RandomItemTable::Roll()`](src/engine/RandomItemTable.cpp:41) for the base weighted roll; add only filtering, rank likelihood, and cooldown checks.
  - Host owns the allow/guard configuration and replicates it through lobby/start payloads. Each kart owner applies the replicated rules at its existing roll, preserving the current one-local-kart plus remote-puppet architecture.
  - Frequency is a minimum seconds interval per item, with a global interval and a per-kart interval. Rank likelihood is configurable per item; Thunderbolt defaults exclude ranks 2–5 and favor ranks 6–8.
  - Use a bounded protocol extension with validation and self-checks; do not change offline item behavior. Award events use the existing event payload; each peer records the award when it arrives, avoiding a new payload field or asynchronous item grants.
- **Tasks:**
  - [x] Trace item-grant and host lobby/start replication paths.
  - [x] Add validated host item-rule storage and protocol serialization.
  - [x] Add host dynamic allow/guard UI with item selection, global/per-kart seconds sliders, and rank likelihood controls.
  - [x] Apply allow/guard, frequency, and rank rules at the owner-local human roll in [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:217).
  - [x] Add focused self-checks and run [`build_check.bat`](build_check.bat). Runtime multiplayer verification remains pending.
- **Implementation status (2026-12-28):** protocol 38 item rules, lobby/start replication, host storage/editor, owner-local roll filtering, and award bookkeeping are implemented in code. [`build_check.bat`](build_check.bat) passes. Runtime multiplayer verification remains pending.
- **Attempts:**
  1. Added protocol rule structs and initial serialization; build passed, but award behavior was not wired.
  1a. Added a rank-roll self-check with an incorrect expected boundary; build failed the assertion. Corrected the test expectation from 74/75 to 24/25 to match the rank-5 weight of 25; rebuild passed.
  2. Added duplicate `ItemRuleRankAllowed`; build failed with C2084. Removed the duplicate and rebuilt successfully.
  3. Directly included [`NetSession.h`](src/engine/network/NetSession.h) in [`update_objects.c`](src/update_objects.c); C/C++ type errors resulted. Replaced it with a C bridge, but the award flow remained incomplete.
  4. Rolled back the incomplete feature-8 edits in [`NetProtocol.h`](src/engine/network/NetProtocol.h), [`NetSession.cpp`](src/engine/network/NetSession.cpp), [`NetSession.h`](src/engine/network/NetSession.h), [`update_objects.c`](src/update_objects.c), [`race_logic.h`](src/racing/race_logic.h), and [`net_selfcheck.cpp`](tests/net_selfcheck.cpp). Reimplementation will use explicit allow/guard modes, host-authoritative requests/grants, and validated item-window pending states.
  5. Removed the later partial protocol/session/roll edits as well; no incomplete item-rule code remains. Restart with a small owner-local rule path and replicated award ticks.
  6. Added protocol rule structs and changed [`HandleEventPacket()`](src/engine/network/NetSession.h:453) to accept a peer argument without updating its definition/callers. Build failed with C2511/C2677/C2597/C3867/C2568. Rolled back the incomplete item-rule files and restored the clean baseline; rebuild passed.
  7. Simplified the clean restart: replicate rules only and use the existing event payload for award notifications. Cooldowns are recorded on receipt, avoiding payload-layout changes and pending item-window grants.
  8. A delegated session-only increment added host rule storage/replication and award bookkeeping in [`NetSession.h`](src/engine/network/NetSession.h) and [`NetSession.cpp`](src/engine/network/NetSession.cpp); [`build_check.bat`](build_check.bat) passed. This is only partial: roll integration and host UI are absent, and the 12-kart expansion has not started. The overall feature approach has now failed repeatedly, so the loop guard requires owner direction before further edits.

### Expand karts beyond eight (2026-12-28): Luigi2 retry rolled back; checkpoint preserved
- Preserve the character-select flow.
- Allow multiple players to select the same character with different colors, including multiple Yoshi karts.
- Support 12 karts (owner decision 2026-12-28; avoid a larger redesign).
- Duplicate characters are distinguishable variants: at least Luigi2 and Mario2, with darker variant colors (Luigi2 dark green, Mario2 dark red).
- **Architecture findings from read-only review:** keep the eight base physics/texture tables unchanged and use a separate 12-entry variant identity for lobby/network/spawn/rank/render/palette state. Do not blindly change [`NUM_PLAYERS`](include/defines.h:139) to 12 because vanilla/offline controller and character-menu behavior is limited to 1–4 local players.
- Capacity must cover engine storage, network masks, spawn grids, rank/LUT/render arrays, and per-kart palette buffers. [`StartPayload::startMask`](src/engine/network/NetProtocol.h:515), battle masks, and 8x8 hit-dedupe tables need widening to at least 12 bits/entries.
- **Retry decision:** use the 12 variant IDs as kart identity in lobby, network results, and Grand Prix scoring. Luigi and Luigi2 therefore cannot overwrite each other; exact duplicate variant IDs remain blocked. [`Player::characterId`](include/common_structs.h:369) stays the base character for physics, audio, textures, and asset tables. The eight-kart cap remains unchanged; this does not enable 12 simultaneous karts.
- **Step 1 findings:** [`ResultPayload`](src/engine/network/NetProtocol.h:748), [`GpStartPayload`](src/engine/network/NetProtocol.h:800), and [`GpOverPayload`](src/engine/network/NetProtocol.h:841) currently size result/stat arrays and GP totals with [`kNumCharacters`](src/engine/network/NetProtocol.h:94) = 8. [`GpStartPayload::presentMask`](src/engine/network/NetProtocol.h:818) is also 8-bit. [`NetSession::GpAwardCharOrder()`](src/engine/network/NetSession.cpp:1705), [`NetPuppet::ProvideRaceResult()`](src/engine/network/NetPuppet.cpp:1606), and the GP overlay use the same 8-identity assumption. The first edit widens only the wire layout and its two unsafe snapshot copies; scoring and selection follow in separate build-checked steps.
- **Step 1 attempt 1:** widened GP payload arrays/helpers and the 16-bit presence mask, then [`build_check.bat`](build_check.bat) failed `place[0] == 0 && place[1] == 1 && place[2] == 2 && place[3] == 3` at [`tests/net_selfcheck.cpp`](tests/net_selfcheck.cpp:619). The test’s `place` array was uninitialized while the helper now initializes 12 entries instead of 8, exposing missing test setup. Enlarged some test arrays and reran.
- **Step 1 attempt 2:** the next build failed `n == 4` at [`tests/net_selfcheck.cpp`](tests/net_selfcheck.cpp:638). The remaining GP self-check arrays were still 8 elements, so the widened helpers read/write past them.
- **Step 1 result:** attempt 3 sized every GP self-check array to 12 and added a Luigi/Luigi2 independent-scoring assertion. [`build_check.bat`](build_check.bat) then printed `OK`; the wire layout now uses 12 variant identities and a 16-bit presence mask. Selection and palette changes are still paused.
- **Step 2 scope/result:** [`NetSession`](src/engine/network/NetSession.h:181) and [`NetPuppet::ProvideRaceResult()`](src/engine/network/NetPuppet.cpp:1606) were changed to produce and archive variant identities, while [`Player::characterId`](include/common_structs.h:369) stayed the base character for engine tables. The quiet build passed. The audit found two remaining display boundaries: [`FillPodiumCeremony()`](src/engine/network/NetPuppet.cpp:1462) wrote variant IDs into eight-entry engine arrays, and [`CharacterColor()`](src/port/ui/NetOverlay.cpp:164) plus name lookups could index eight-entry arrays with Luigi2.
- **Retry rollback:** subsequent overlay edits introduced an error in [`BattleResultFace()`](src/port/ui/NetOverlay.cpp:648), and the variant path remained incomplete. All files changed since checkpoint `d6e46d704` were restored. [`build_check.bat`](build_check.bat) printed `OK` afterward. The earlier item-rule work remains committed; the Luigi2 retry is not enabled and was not committed.
- **Release 1.0.3:** bumped [`CMakeLists.txt`](CMakeLists.txt:6) to `1.0.3` because the checkpoint changes the multiplayer protocol from 37 to 40 and the fork already has a `1.0.2` tag. The release includes the item-rule work and related bug fixes; the incomplete Luigi2 retry is not included.
- **Persistence request (2026-12-28):** "the item settings need to be saved to the cfg json". Expected: host item-rule settings persist in the existing cfg JSON configuration, survive restart, and are restored into the host lobby. This is a new task after release 1.0.3; the existing 1.0.3 tag remains unchanged.
- **Persistence implementation:** [`SerializeItemRule()`](src/engine/network/NetProtocol.h:1265) and [`ParseItemRule()`](src/engine/network/NetProtocol.h:1276) provide bounded text serialization for every rule field. [`SaveItemRulesToConfig()`](src/engine/network/NetSession.cpp:86) writes `gMultiplayer.ItemRule0..15` through the existing CVar store and clears removed slots; [`LoadItemRulesFromConfig()`](src/engine/network/NetSession.cpp:98) restores valid entries during [`HostGame()`](src/engine/network/NetSession.cpp:114). Malformed or missing entries are ignored. The round-trip self-check covers all persisted fields. [`build_check.bat`](build_check.bat) passes, and the owner confirmed save/reload after restart. The existing 1.0.3 tag remains unchanged.
- Recommended order: identity/capacity contract and self-checks; engine/storage widening with offline behavior preserved; protocol/roster/start mapping; spawn/rank/render buffers; palette darkening and variant labels; then host item rules on the same protocol.

## Decisions
- Reuse existing implementations and investigations where the report overlaps them; only the unresolved behavior is reopened.
- Handle complaints sequentially and record each investigation, check, and result in this plan.
- Do not commit automatically.

## Key findings
- Intake recorded before code exploration, per bug-intake workflow.
- [`func_8007AFB0()`](src/update_objects.c:2388) is the actual human item-window grant path; it currently rolls without a player-id-aware policy. [`func_8007B34C()`](src/update_objects.c:2517) advances that window, so a host award must be applied before this state advances.
- [`func_80059AC8()`](src/code_80057C60.c:1054) only updates item windows for the screen layout's local human players; netplay uses `SCREEN_MODE_1P`, so remote human awards must remain owner-driven rather than being rolled by the host for puppets.
- [`NetProtocol.h`](src/engine/network/NetProtocol.h:52) is currently protocol 37; [`LobbyPayload`](src/engine/network/NetProtocol.h:492) and [`StartPayload`](src/engine/network/NetProtocol.h:506) are the existing host configuration replication seams.
- [`kMaxPlayers`](src/engine/network/NetProtocol.h:73), [`NUM_PLAYERS`](include/defines.h:139), and the engine's `gPlayers[NUM_PLAYERS]` array are all fixed at eight. Expanding beyond eight requires a coordinated engine/network change, not just a lobby slider.
- [`RandomItemTable::Roll()`](src/engine/RandomItemTable.cpp:41) already supports weighted rank tables and blacklisting, but has no time/rank-likelihood policy or player identity.
- [`RaceManager_GetRandomHumanItem()`](src/engine/RaceManager.cpp:205) and [`RaceManager_GetRandomCPUItem()`](src/engine/RaceManager.cpp:217) are the shared grant entry points; human rolls are called from [`update_objects.c`](src/update_objects.c:2392), while CPU rolls are called from [`code_80005FD0.c`](src/code_80005FD0.c:7165).
- [`LobbyPayload`](src/engine/network/NetProtocol.h:492) and [`StartPayload`](src/engine/network/NetProtocol.h:506) are the existing host-authoritative lobby/start replication seams.
- [`MultiplayerWindow::DrawSessionWidgets()`](src/port/ui/MultiplayerWindow.cpp:445) contains the host map list, CPU slider, CC combo, and host-only settings UI.
- All 30 pre-existing plans were read on 2026-12-28.
- [`plans/bugfix-8-player-testing.md`](bugfix-8-player-testing.md) already records rank-based thunder/flash balancing, a shared three-second countdown, owner-only strike release, follower name-tag distance scaling, and a Linux font-loading fallback. The new report reopens the still-pending runtime behavior rather than duplicating that analysis.
- [`plans/bugfix-battle-name-balloon-overlap.md`](bugfix-battle-name-balloon-overlap.md) records battle-only name height and drawing-order findings relevant to visibility, but the new flicker/distance complaint is a separate race-path investigation.
- [`plans/bugfix-multiplayer-followups.md`](bugfix-multiplayer-followups.md) records the earlier Linux default-font fallback; the new request needs a configurable Linux default font, not another unconditional fallback.
- [`plans/bugfixes.md`](bugfixes.md) already contains result-screen total/lap times, but the new request is for lap and time information during gameplay.
- [`plans/item-replication.md`](item-replication.md) records triple-shell replication and known hit-consumption ceilings relevant to the Green Shell complaint.
- [`plans/character-tile-picker.md`](character-tile-picker.md) and [`plans/multiplayer-plan.md`](multiplayer-plan.md) establish the current eight-row, character-keyed roster and unique-character lobby rule that the kart expansion request will replace.

## Tasks
- [x] 1. Read all existing plans and reconcile this intake with existing entries.
- [x] 2. Investigate and fix name-tag visibility, flicker, and distance behavior (build checked; visual verification pending).
- [x] 3. Investigate and fix host obstacle synchronization (build checked; runtime verification pending).
- [x] 4. Investigate and fix flash timing and multiplayer hit coverage (build checked; runtime verification pending).
- [x] 5. Add in-game lap and time display for nearby/following standings (build checked; visual verification pending).
- [x] 6. Investigate and fix triple Green Shell protection (build checked; runtime verification pending).
- [x] 7. Add a configurable Linux default font fallback for garbled names (build checked; Linux verification pending).
- [x] 8. Implement host dynamic ultimate-item allow/guard list with global/per-kart frequency and rank likelihood controls (build checked; runtime verification pending).
- [x] 11. Persist host item rules in the existing JSON configuration and verify serialization, build checks, and runtime restart restoration.
- [ ] 9. Add Luigi2 and other existing color variants within the eight-kart field, with variant-aware GP identity (rolled back; not implemented).
- [ ] 10. Run focused checks and `build_check.bat`; update all affected plans.

## Next step
Commit and push the reviewed persistence change to the fork as explicitly requested by the owner. Keep version 1.0.3 and its existing tag unchanged. [`controllerPak_header.sav`](controllerPak_header.sav) remains excluded, and the rolled-back Luigi2 work must not be resumed without a complete variant-identity design.
- **Network capacity step completed:** [`StartPayload::startMask`](src/engine/network/NetProtocol.h:567), the session start/mid-race/Battle masks, and their Start serialization now use 16 bits. A slot-12 round-trip check passed. [`GpStartPayload::presentMask`](src/engine/network/NetProtocol.h:816) remains an eight-bit base-character mask. The kart cap remains eight for now.
- **Storage step completed:** [`gPlayers`](src/main.c:74) now uses [`MAX_KART_SLOTS`](include/defines.h:140) = 12; [`NUM_PLAYERS`](include/defines.h:139) and offline loops are unchanged. The build passed.
- **Spawn boundary correction:** raising [`kMaxPlayers`](src/engine/network/NetProtocol.h:76) to 12 changed existing eight-player protocol/ranking behavior. [`build_check.bat`](build_check.bat) failed with `Assertion failed: r[1] == 0 && r[3] == 1` at [`tests/net_selfcheck.cpp`](tests/net_selfcheck.cpp:485). The unsafe bounds changes were reverted: the cap is back to eight, selection storage is back to eight, and the spawn loop/offsets are back to the original grid. Earlier bug fixes and item-rule work remain intact.
- **Rollback verification:** [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`, including the slot-12 mask round-trip. The current green tree retains the earlier bug fixes, item rules, variant identity table, 16-bit slot masks, and 12-slot [`gPlayers`](src/main.c:74) allocation. The eight-slot spawn/selection behavior is restored; no further expansion edits were made in this step.
- **Bounded duplicate-variant design (read-only):** keep [`kMaxPlayers`](src/engine/network/NetProtocol.h:76) and [`NUM_PLAYERS`](include/defines.h:139) at eight for existing behavior. Use the 12-entry [`kKartVariants`](src/engine/network/NetProtocol.h:99) only as the future roster identity table. Store variant identity separately from `Player::characterId` so base physics/texture tables stay unchanged. Do not enable slots 8–11 until selection, networking, spawn positions, rank/LUT arrays, rendering buffers, and palettes are updated together. The first implementation step should add focused identity/slot-mapping checks without changing the current eight-player race.
- **Duplicate selection investigation:** [`NetSession::SetCharacter()`](src/engine/network/NetSession.cpp:268) rejects duplicate base characters, and [`load_kart_palette()`](src/kart_dma.c:667) always copies the base character palette. The first attempt was reverted because GP results used base character identity. The retry will use variant identity for GP results instead of changing to slot-based scoring; exact duplicate variant IDs remain blocked.
- **Current item-rule status:** [`DrawItemRuleControls()`](src/port/ui/MultiplayerWindow.cpp:389) supports default items plus explicit add/edit/remove custom rules, **Ban** and **Limit** modes, real default rank percentages, and one optional shared per-kart cooldown (0 = disabled). [`RaceManager_GetRandomHumanItemForPlayer()`](src/engine/RaceManager.cpp:219) applies the replicated rules at the owner-local roll. Build and self-checks pass; runtime multiplayer verification remains pending.
- **Persistence verification (2026-12-28):** [`build_check.bat`](build_check.bat) returned OK; [`logs/build_check.log`](logs/build_check.log) contains all net and TCP self-check passes. The full rule round-trip checks item ID, mode, cooldowns, legacy rank bounds, and every rank weight. The owner confirmed actual JSON save/reload after restarting and reopening the host lobby.

## Open questions / blockers
- Runtime multiplayer verification of item rules remains pending; build success is not runtime confirmation. The multiplayer protocol is now version 40, so peers need matching versions.
- The Luigi2 retry was rolled back and is not part of the checkpoint. [`controllerPak_header.sav`](controllerPak_header.sav) remains untracked and was not committed.
