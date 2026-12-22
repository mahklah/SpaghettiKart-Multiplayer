# Consolidated bugfix plans

Canonical bug log compacted on 2026-12-22. Complaints are retained verbatim in owner order; existing bug and request identifiers are unchanged.

**Verification note:** “Build green”, “build passed”, and self-check messages below are historical implementation records, not current runtime verification. No build or runtime check was run for this documentation-only compaction. Owner-confirmed and owner-retest-passed states are retained as recorded; pending, open, blocked, and closed states are not upgraded.

## Canonical bug index

### Bug 1 — hit feed placement and scaling
> "put the feed in top right and scale it better to the screen size."
- **Status:** fixed, untested.
- **Fix:** [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) now uses shared right-aligned, window-scaled feed banners. Historical build/self-checks passed; runtime verification remains pending.

### Bug 2 — balloon count, conditional hits, and removed totals
> "bring back the balloon count, you are now only showing the hit count. the hit count should only be shown if the option is activated. also remove total hit counts and the total players alive count."
- **Status:** fixed, untested.
- **Fix:** [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) restored the balloon column, made the hit column conditional at that time, and removed alive/total-hit totals. Historical build/self-checks passed; runtime verification remains pending. The later always-on-feed request supersedes the option-gating part.

### Bug 3 — ghost bomb vanished without damaging the live kart
> "the ghost bomb does not detonate another player, it simply disappears and the other player takes no damage."
- **Status:** fixed, untested.
- **Fix:** [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) and [`race_logic.c`](../src/racing/race_logic.c) deduplicate ghost-hit reports and apply the victim-owner tumble/balloon damage path. Historical build/self-checks passed; runtime verification remains pending.

### Bug 4 — green shell remains after a hit
> "green shells sometimes hit the target but remain there"
- **Status:** fixed, untested.
- **Fix:** [`NetSession.cpp`](../src/engine/network/NetSession.cpp) preserves the consume owner slot through relay and allows filler-slot consume validation. Historical build/self-checks passed; runtime verification remains pending.

### Bug 5 — green shell hit did not damage the target
> "green shells sometimes hit the target but it does not damage the player"
- **Status:** fixed, untested.
- **Fix:** [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) uses shared hit deduplication and the victim-owner tumble/balloon trigger path. Historical build/self-checks passed; runtime verification remains pending.

### Bug 6 — stale shells at a new match
> "after starting a new match, one player had 3 green shells from the start orbiting around him"
- **Status:** fixed, untested.
- **Fix:** [`NetSession.cpp`](../src/engine/network/NetSession.cpp) clears queued item events at the fresh-race reset. Historical build/self-checks passed; runtime verification remains pending.

### Bug 7 — client could toggle the Battle hit log
> "battle hit log on the client shouldn't be toggable. it is a server setting, the host sets it"
- **Status:** fixed, untested.
- **Fix:** [`NetProtocol.h`](../src/engine/network/NetProtocol.h), [`NetSession.cpp`](../src/engine/network/NetSession.cpp), and [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp) made the setting host-authoritative and disabled the client toggle. Historical build/self-checks passed; the later always-on-feed request supersedes the toggle.

### Bug 8 — balloon-pop bump missing from the hit feed
> "if i bump into somebody with high speed and weight the other player loses a balloon but it doesn't show in the hit feed (should be like \"player hit player with bump\")"
- **Status:** fixed, untested.
- **Fix:** [`race_logic.c`](../src/racing/race_logic.c), [`player_controller.c`](../src/player_controller.c), [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp), and [`NetProtocol.h`](../src/engine/network/NetProtocol.h) added bump contact/cause reporting and feed wording. Historical build/self-checks passed; runtime verification remains pending.

### Bug 9 — item self-hits missing from the feed
> "show if players hit themself with items"
- **Status:** fixed, untested.
- **Fix:** [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) and [`NetSession.cpp`](../src/engine/network/NetSession.cpp) allow self-hits and use distinct “hit themselves” wording. Historical build/self-checks passed; runtime verification remains pending.

### Bug 10 — self-hit feed must require actual balloon loss
> "only show \"hit themselves\" if they actually lose a balloon. if you have a star active, you won't get hit."
- **Status:** fixed, untested; round-4 owner confirmation: works (no kill feed under star).
- **Fix:** [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) suppresses feed events for Star/Boo-immune victims. Historical build/self-checks passed; the owner confirmation is the recorded runtime evidence.

### Bug 11 — mutual speed bump counted only once
> "in the test, both players speed bumped into each other and only 1 message, but also only one hit was registered (instead of two, if both lose a balloon)."
- **Status:** fixed, untested; round-4 owner confirmation: works (both lose a balloon and the hit event counts).
- **Fix:** [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) uses ordered attacker/victim deduplication keys so the two directions of a mutual bump are distinct. Historical build/self-checks passed; the owner confirmation is the recorded runtime evidence.

### Bug 12 — simultaneous feed events overwrite each other
> "the feed in the top right, is it possible if two events happen at the same time, they get overwritten? if so, make a feed that adds the new event below the old event, if that is still active."
- **Status:** fixed, untested; round-4 owner confirmation: solved.
- **Fix:** [`NetFeed.h`](../src/engine/network/NetFeed.h) and [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp) increased feed capacity and pinned the stacking contract. Historical build/self-checks passed; the owner confirmation is the recorded runtime evidence.

### Bug 13 — lap counter shown in Battle mode
> "don't show lap 1/3 this is no longer a race game in bomb mode"
- **Status:** fixed, untested; round-4 owner confirmation: fixed (no laps).
- **Fix:** [`render_objects.c`](../src/render_objects.c) suppresses the lap counter in Battle. Historical build/self-checks passed; the owner confirmation is the recorded runtime evidence.

### Bug 14 — dead player disappears from the Battle ranking
> "the player who is dead is no longer shown on the ranking list, he should remain there just marked as \"ghost\" or when the ghost died as \"dead\""
- **Status:** fixed, untested.
- **Fix:** [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) retains eliminated participants and displays GHOST/DEAD states. Historical build/self-checks passed; runtime verification remains pending.

### Bug 15 — winner ceremony needs timed presentation
> "after a player wins, wait a few seconds and then show a big messages - Playname WINS - then wait a few seconds before going back to the menu."
- **Status:** fixed, untested.
- **Fix:** [`NetProtocol.h`](../src/engine/network/NetProtocol.h), [`NetSession.cpp`](../src/engine/network/NetSession.cpp), [`race_logic.c`](../src/racing/race_logic.c), and [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) implement the wait → large winner banner → wait → menu/lobby ceremony. Historical build/self-checks passed; runtime verification remains pending.

### Bug 16 — winner banner used a character name
> "ok don't say \"Mario WINS\" just say the players name."
- **Status:** blocked / ABORTED on owner order 2026-12-19 23:11; no code change was made for this entry.
- **Fix:** none in the aborted entry. The related CPU-filler winner-name fallback is tracked separately by Bug 39.

### R1 — original N64 Battle score-screen request
> "also there is an original n64 ingame score screen for battle, a list of all players with their respective rank (who died first to the one who is still alive). first place looks happy and the other look sad. they are listed with with their portrait of their kart. how could we activate this? i'm sure it is in the code."
- **Status:** implemented, build green; manual LAN verification pending (2026-12-19) in the request entry. **Historical conflict:** the round-6 abort record separately marks R1 blocked/aborted before investigation completed; compaction does not resolve that contradiction.
- **Decision/fix:** adapt the original portrait and happy/sad visuals into an eight-player, winner-first elimination-ranked net result board; leave offline behavior unchanged. [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp), [`NetProtocol.h`](../src/engine/network/NetProtocol.h), [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp), [`NetSession.cpp`](../src/engine/network/NetSession.cpp), and [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp) contain the implementation and historical build/self-check record.

### Bug 17 — post-detonation ghost roaming and markings
> "if you detonate as ghost, you may still roam around as an actual ghost. you can no longer explode other karts, you are and actual ghost. (still marked as dead though)"
- **Status:** implemented, build green, manual verification pending (not confirmed fixed).
- **Fix:** [`effects.c`](../src/effects.c) and [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) implement a netplay-only roaming-ghost conversion, preserve the DEAD marking, and prevent further detonations; offline detonation remains unchanged. Historical build/self-checks passed; two-rig verification remains pending.

### Bug 18 — delayed bomb-to-ghost transition
> "there should be some transition time, first a bomb, big explosion, smoke, then turn into ghost kart."
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`effects.c`](../src/effects.c) and [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) implement a netplay-only 18-frame bomb/explosion/smoke transition; offline detonation remains unchanged. Historical build/self-checks passed; visual confirmation remains pending.

### Bug 19 — detonated ghosts could use or pick up items
> "they can no longer pick up items or shoot item"
- **Status:** implemented, build green, verification pending.
- **Fix:** [`actors.c`](../src/racing/actors.c) and the related netplay item paths block detonated-ghost item use and pickup. Historical build/self-checks passed; manual verification remains pending.

### Bug 20 — detonated ghosts collided with bananas and obstacles
> "they no longer drive over bananas or other obstacles. treat them as ghost like if they have the ghost item (except they are slightly visble to other players, less than now)"
- **Status:** implemented, build green, verification pending.
- **Fix:** [`render_objects.c`](../src/render_objects.c), [`render_player.c`](../src/render_player.c), and [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) add ghost collision/item guards and reduced remote visibility. Historical build/self-checks passed; manual verification remains pending.

### Bug 21 — bomb-ghost hit reaction and delayed transition
> "if a bomb ghost hits a target, there needs to be a stumbling effect. both should launch into the her, and after that the transition to ghost starts."
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`race_logic.c`](../src/racing/race_logic.c), [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp), and [`NetProtocol.h`](../src/engine/network/NetProtocol.h) mirror a mutual tumble/launch effect to peers, then run the delayed explosion/smoke transition. Historical build/self-checks passed; visual two-rig confirmation remains pending. The recorded interpretation of “launch into the her” is “launch into the air”.

### Bug 22 — ghost visibility
> "also the ghost of a player should be even less visible, and their name tag above them should be transparent aswell (maybe even show a dead or ghost icon)"
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`render_player.c`](../src/render_player.c) and [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) reduce remote detonated-ghost alpha. Historical build/self-checks passed; visual confirmation on another player’s screen remains pending.

### Bug 23 — name-tag transparency and status icon
> "their name tag above them should be transparent aswell (maybe even show a dead or ghost icon)"
- **Scope:** second clause of round 9 item 2; the full original complaint is retained under Bug 22.
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`Text.cpp`](../src/engine/actors/Text.cpp) makes ghost name tags transparent with an idempotent DEAD text suffix. Historical build/self-checks passed; visual confirmation remains pending.

### Bug 24 — active bomb labelled GHOST in the ranking box
> "the player first turns into "BOMB" and that should be represented in the ranking box, now it is "GHOST" which is wrong."
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) distinguishes BOMB from detonated GHOST/DEAD states. Historical build/self-checks passed; visual confirmation remains pending.

### Bug 25 — bomb-forming hit did not say “killed”
> "if a player turns into a bomb - say in the hit feed that "playerx killed playery with green shell""
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) uses “killed” wording when the hit removes the victim’s final balloon while preserving attacker, victim, and cause names. Historical build/self-checks passed; visual confirmation remains pending.

### Bug 26 — bomb name tag did not oscillate yellow to red
> "while you're at it, the playername above the bomb should oscilate from yellow to red "
- **Status:** implemented, build green, visual verification pending. The original entry also contains contradictory stale text: “Attempts: none yet” and “Fix: pending”; that conflict is retained for owner review.
- **Fix:** [`Text.cpp`](../src/engine/actors/Text.cpp) and [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp) implement the active-bomb yellow-to-red pulse. Historical build/self-checks passed; visual confirmation remains pending.

### Bug 27 — ghost name tag was not very transparent
> "the player name above the ghost should be very transparent"
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`Text.cpp`](../src/engine/actors/Text.cpp) lowers the detonated-ghost name-tag alpha while retaining the DEAD suffix. Historical build/self-checks passed; visual confirmation remains pending.

### Bug 28 — name tags should use character colors
> "what if the player nametags have their respective colors just like in the ranking  board, like LUIGI is GREEN and MARIO is RED."
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`Text.cpp`](../src/engine/actors/Text.cpp) reuses the ranking-board character palette for overhead names. Historical build/self-checks passed; visual confirmation remains pending.

### Bug 29 — DEAD player name color
> "the \"DEAD\" players should be black in name color"
- **Status:** implemented, build green, visual verification pending.
- **Fix:** [`Text.cpp`](../src/engine/actors/Text.cpp) uses black RGB for DEAD names while retaining very-transparent alpha. Historical build/self-checks passed; visual confirmation remains pending.

### Bug 30 — result changes not visible / vanilla score-screen question
> "it changed nothing. is that even there? i'm fine if it is impossible to get the vanilla battle score screen"
- **Status:** investigated, no code defect found; owner accepted that vanilla activation is not required.
- **Fix:** no further code change was needed. The custom result board and post-match menu were present and active; the reproduction had only three result rows, and the stock N64 menu remains suppressed for netplay.

### Bug 31 — CPU-only Battle should end
> "if only CPU players are left in BATTLE mode, end the game."
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp), [`NetProtocol.h`](../src/engine/network/NetProtocol.h), and [`net_selfcheck.cpp`](../tests/net_selfcheck.cpp) make the host enter the existing result flow when only CPUs remain. Historical build/self-checks passed; runtime verification remains pending.

### Bug 32 — adaptive original-style result screen
> "if there are less or more than 4 players, MAKE IT WORK SOMEHOW. like the original end screen. with the boxes, the happy frown face. just lower or extend it"
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) renders an adaptive portrait grid with up to four boxes per row, happy/sad faces, and no duplicate remaining-player menu. Historical build/self-checks passed; runtime verification with fewer and greater than four participants remains pending.

### Bug 33 — result cards need hit count and time alive
> "hmm ok that looks better now, i think it is not possible to get the actual N64 battle end screen here. so lets go with this. you can keep that screen and expand it with stats, like hit count and time alive."
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`NetProtocol.h`](../src/engine/network/NetProtocol.h), [`NetSession.cpp`](../src/engine/network/NetSession.cpp), [`NetPuppet.cpp`](../src/engine/network/NetPuppet.cpp), and [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) carry per-slot hits and host-authoritative alive time onto the result cards. Historical build/self-checks passed; runtime verification remains pending.

### Bug 34 — result screen should fill the viewport
> "scale it to screen, it's an end screen, make it big"
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) derives the result panel and cards from the available viewport while retaining the adaptive grid and stats. Historical build/self-checks passed; runtime verification remains pending.

### Bug 35 — result dismissibility, size, and remaining balloons
> "the score screen is now persistent i cannot click it away. it looks bad and should be a little smaller. also balloons remaining should go in there"
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`NetProtocol.h`](../src/engine/network/NetProtocol.h), [`NetSession.cpp`](../src/engine/network/NetSession.cpp), and [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) add click/Close dismissal, a moderate size cap, and remaining-balloon values. Historical build/self-checks passed; runtime verification remains pending.

### Bug 36 — freeze the Battle and let the host restart
> "i don't like that i goes back to main menu at all. people click around. maybe just freeze/pause the game for everyone and let the host start a new game. the host should jump into the multiplayer menu after a game ended."
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`NetSession.cpp`](../src/engine/network/NetSession.cpp) and [`race_logic.c`](../src/racing/race_logic.c) implement a frozen result hold, host-only multiplayer-menu opening, and restart path. Historical build/self-checks passed; runtime verification remains pending.

### Bug 37 — result Close controller shortcut
> "for the close button, you also need to offer a button on the controller, most players play it with a controller, it needs to correspond their controller mapping."
>
> "start + b is sufficient. the cryptic input of the controller is useless"
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) supports mouse Close and the Start + B shortcut with the plain `Close (Start + B)` label. Historical build/self-checks passed; runtime verification remains pending.

### Bug 38 — other players’ ghosts on the minimap
> "remove the ghosts from the minimap for other players"
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`render_objects.c`](../src/render_objects.c) skips other netplay players’ post-detonation ghost markers while retaining active and local markers. Historical build/self-checks passed; runtime verification remains pending.

### Bug 39 — CPU winner name lacks CPU identity
> "if all human players die it says "Mario WINS" (which is probaly the last human player, but it doesn't say the name) instead it should say "CPU (Toad) WINS" or whatever the character is"
- **Status:** implemented, build green, runtime verification pending.
- **Fix:** [`NetOverlay.cpp`](../src/port/ui/NetOverlay.cpp) uses the captured CPU character and formats unclaimed winners as `CPU (<character>) WINS`; human names remain unchanged. Historical build/self-checks passed; runtime verification remains pending.

### Bug 40 — kart collision and bomb detonation
> "if somebody drives into a bomb, the bomb will also dissappear (turn into a ghost)"
>
> "what did you do? the point of the bomb is, to have one shot to remove a balloon from another player. if i as an alive player drive into the bomb from behind, we both detonate, i loose a balloon and the bomb dies (turns into a ghost)"
- **Owner clarification:** The intended behavior is a mutual detonation: the alive player loses one balloon, and the bomb also completes its ghost transition. My previous edit incorrectly suppressed that detonation and must be reverted.
- **Status:** reverted incorrect edit; intended behavior restored, build green; runtime confirmation pending.
- **Fix:** the incorrect bomb+live suppression was reverted. The alive kart receives the tumble/balloon-loss behavior and the bomb completes its ghost transition; no BombKart source change remains in this bug’s working diff. Historical build/self-checks passed.

## Mixed Grand Prix work items

### Work item 1 — alphabetical map list with Battle tags
> "sort the map list alphabetically but put a [battle] tag to the battle maps"
- **Status:** implemented, untested in-game; build passed.
- **Fix/decision:** sort the selected Grand Prix map list alphabetically and tag Battle maps in the picker and selected list. The mixed-GP plan still records the selected-list alphabetical-order discrepancy for owner review. Historical build passed; in-game verification remains pending.

### Work item 2 — Battle timer only under one minute
> "in battle maps, only show the timer of one minute is left"
- **Status:** implemented, untested in-game; build passed.
- **Fix/decision:** show the Battle countdown only when 60000 ms or less remains. Historical build passed; in-game verification remains pending.

### Work item 3 — per-track score screens and winner presentation
> "i like a score screen after every track,  bring back the \"player wins\" and the nice graphics for battle mode aswell as for the other races. show the points also in the score screen tiles. but just for like 10 seconds and start the next match."
- **Status:** implemented, untested in-game; build passed.
- **Fix/decision:** show portrait result tiles, winner presentation, and points after every track, including Battle, and advance after 10 seconds. A session-owned result timestamp replaced the incorrect Battle timestamp for normal races. Historical build passed; in-game verification remains pending.

### Work item 4 — Versus hit feed
> "streamline the hit feed from battle also to normal races (versus)"
- **Status:** implemented, untested in-game; build passed.
- **Fix/decision:** reuse hit-feed reporting in normal races, including puppet collisions; Battle counters, triggers, and balloon behavior remain Battle-only. The later always-on-feed request makes announcements unconditional. Historical build passed; in-game verification remains pending.

### Work item 5 — own red shell hits self after a round
> "i was first and my own red shells hit me after a round i think"
>
> "It happened during the same race, and it was a shell I fired."
>
> "My kart actually spun out from my own shell."
- **Recorded status for this complaint:** fixed, untested in-game; build passed.
- **Fix/history:** a non-Battle owner-collision guard was applied for this complaint. Later red-shell collision work was abandoned at owner request and the shooter-immunity guard was reverted; see Additional request 4. No current runtime verification is claimed.

## Mixed Grand Prix additional requests

### Additional request 1 — direct Close on end score screen
> "the end score screen should have a close button and not hold a button (either mouse or gamepad button) - we did that before in battle score screen."
>
> "to close is START OR B - (show the buttons on the close button of the respective controller for example (B = STRG (keyboard) = X (xbox controller). i sure you can see that config somethwere"
- **Status:** implemented for per-track and finale screens, untested in-game; build passed. The later owner clarification selects Start OR B with mapped physical-button labels.
- **Fix/decision:** use a direct Close button and the latest recorded Start OR B behavior with the respective mapped button names. Historical build/self-checks passed; in-game mapping and readability verification remains pending.

### Additional request 2 — more result information
> "add more information in the battle end screen, like how many hits you did, how many balloons you had left. in the normal races, show total and lap times."
- **Status:** implemented for host and client result data, untested in-game; build passed.
- **Fix/decision:** carry host-produced per-character total/lap times and per-slot Battle statistics in the GP result payload, archive them per race, and render larger readable values. Historical build/self-checks passed; in-game verification remains pending.

### Additional request 3 — experimental CC tag
> "in the multiplayer menu, tag everything above 150cc as [experimental]"
- **Status:** implemented, untested in-game; build passed.
- **Fix/decision:** append `[experimental]` to CC labels above 150 in host and guest labels. Historical build passed; in-game verification remains pending.

### Additional request 4 — red shell survives collisions
> "the thing with the red shell is another bug, it seems like if the red shell hits anything, like another green shell, it keeps going. it usually doesn't survive that long. revert the immunity of the shooter of the red shell, but make sure the red shell can break by obstacles."
- **Status:** blocked; later abandoned at owner request, with no further red-shell collision work planned.
- **Fix:** no collision fix was confirmed. The shooter-immunity guard was reverted; no speculative destruction change was retained.

### Additional request 5 — always-on hit feed
> "the hit feed, just make it default, there doesn't need to be an option for that, everybody wants it all the time."
- **Status:** implemented, untested in-game; build passed.
- **Fix/decision:** make hit announcements and the Battle hits column unconditional, remove the unused toggle API, and ignore legacy protocol bytes while retaining wire compatibility. Historical build/self-checks passed; in-game verification remains pending.

## Client rejoin and running-lobby character selection

### Client rejoin complaint 1 — saved character and running-lobby choice
> "if i rejoin as the client, is still don't have the new character selection. it should automatically select my last character but leave the option to \"choose character\" in the lobby of the running game"
- **Status:** fixed, build passed, in-game verification pending.
- **Fix:** [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp) and [`NetSession.cpp`](../src/engine/network/NetSession.cpp) reuse the character tile picker for takeover, preselect the saved character when available, and provide a safe fallback. Historical build/self-checks passed; in-game verification remains pending.

### Client rejoin complaint 2 — visible lobby preselection
> "in the lobby, the last character should already be preselected an visible as icon in the list. they can just say start race or choose character like in original lobby"
>
> "NO READY BUTTONS PLEASE. THIS IS JUST ABOUT REJOINING THE BATTLE MID RACE."
- **Status:** in progress (section heading); implemented, build passed, in-game verification pending (entry status).
- **Fix:** [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp) adds a visible selected-character preview and saved-character preselection/fallback. No ready button or start-permission change was added. Historical build/self-checks passed; in-game verification remains pending.

### Client rejoin complaint 3 — explicit Rejoin race action
> "for human sakes, there should be first an option to \"rejoin race\" and character selection should be optional above."
- **Status:** implemented, build passed, in-game verification pending.
- **Fix:** [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp) keeps character selection optional above a dedicated Rejoin race action, allowing rejoin with the preselected character. Historical build/self-checks passed; in-game verification remains pending.

## Overlay scaling and slider layout

### Overlay complaint 1 — full-screen menu and visible sliders
> "well it doesn't, can you look at that? the whole overlay menu should be as big as the screen, and scaled to the resolution (4k, in this case). i cannot see what the sliders do"
- **Status:** fixed, untested in-game.
- **Fix:** [`Menu.cpp`](../src/port/ui/Menu.cpp) and [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp) fill the overlay work rectangle, scale to the resolution, and show explicit slider labels/values. Historical build passed; in-game verification remains pending.

### Overlay complaint 2 — overly wide slider rows
> "this is much better now, since the menu actually cover the whole screen. but another weird problem crept in, the sliders are way to wide. it might be suitable for extra small mobile screen, but not for computer screens. there is always a setting label and on another line there is a wide slider. i think it would be better if UI design if the is a label: setting on the same line, maybe except for the track list. heres a screenshot if you know what i mean."
- **Status:** fixed, build passed, in-game verification pending.
- **Fix:** [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp) uses compact inline label/value rows with capped slider widths. The shared slider widget and track list remain unchanged. Historical build passed; in-game verification remains pending.

### Overlay complaint 3 — UI remains too small
> "ok better now, but why not scale everything, higher, so much unused space"
- **Status:** fixed, build passed, in-game verification pending.
- **Fix:** [`Menu.cpp`](../src/port/ui/Menu.cpp) and [`UIWidgets.cpp`](../src/port/ui/UIWidgets.cpp) scale fonts and ImGui style dimensions together and restore the prior style afterward. Historical build/self-checks passed; in-game verification remains pending.

## Verification still open

Pending runtime, visual, two-rig, and in-game checks remain exactly as recorded above. Historical build-green claims are not current runtime verification. No build or runtime verification was run for this documentation-only compaction; all changes remain uncommitted for owner review.
