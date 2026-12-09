# Netplay Grand Prix

## Why this is greenfield (confirmed in code)

- Netplay is hard-wired to a single Versus race:
  - [`NetPuppet.cpp:954`](../src/engine/network/NetPuppet.cpp:954) `gModeSelection = VERSUS;`
  - every [`StartPayload`](../src/engine/network/NetSession.cpp:190) sends `gameMode = 0` — comment: *"net sessions do not run Grand Prix"*.
- The wire already reserves a slot for this: [`ResultPayload { standings[kMaxPlayers] }`](../src/engine/network/NetProtocol.h:358) is declared and **unused**.
- Kart identity is already stable: lobby **slot == the kart == "Luigi"**, preserved across mid-race take-overs by the v10/v12 identity model. So GP points keyed by slot automatically "stick to Luigi, not the player".
- A podium scene is already an asset: `mk:podium_ceremony` ([`RegisterTracks.cpp:216`](../src/engine/registry/RegisterTracks.cpp:216)), driven by the `gGamestate == ENDING` cinematic ([`ceremony_and_credits.c`](../src/ending/ceremony_and_credits.c)), fed by `gCharacterIdByGPOverallRank[8]` and `gPlayerWinningIndex`.
- Vanilla GP is entangled with the save/cup system ([`gCupCourseOrder[5][4]`](../src/menu_items.c:137), `gCourseIndexInCup`, `set_next_course`) and local `gPlayers` — **we deliberately do NOT reuse it**; netplay keeps the engine on `VERSUS` for every race and owns the GP loop itself.

## Decisions taken (owner input)

- Podium: **"funny to have the podium sequence, but if it is too hard just show a score"** → build the net GP loop first, then **spike** the real `mk:podium_ceremony`; fall back to an ImGui scoreboard if the cinematic fights us. The spike is a hard gate before committing to it.
- `save.grandPrixPoints` is cup-completion state, **not** points — do not touch. Net GP points are ephemeral, host-owned, in `NetSession`.

## Open decision (needs owner before implementation)

1. **Do AI filler karts score GP points?** They occupy grid rows but are not lobby slots.
   - Proposed default: **humans only** score. CPU fillers still race and can win a single race, but hold no GP points (their placement just changes how many points drop to the humans behind them). Simplest, matches "points stick to Luigi".
2. **Points table** — proposed MK64 default over up to 8 finishers: `{8, 6, 5, 4, 3, 2, 1, 1}`.

## Architecture (host-authoritative GP loop on top of single Versus races)

```mermaid
flowchart TD
    L[Lobby: host builds GP map list] --> S[Start GP: send StartPayload track 0]
    S --> R[Race i runs as VERSUS, engine unchanged]
    R --> E[Host reads final rank arrays at race end]
    E --> P[Host maps standings to points and broadcasts Result]
    P --> D{more GP tracks left}
    D -- yes, after delay --> N[StartPayload track i+1] --> R
    D -- no --> G[Host broadcasts GpOver final standings]
    G --> POD[Podium spike: load mk:podium_ceremony with net standings]
    POD --> B{ceremony renders cleanly on both rigs}
    B -- yes --> DONE[real podium every client]
    B -- no --> SCORE[ImGui GP scoreboard in NetOverlay]
    DONE --> L
    SCORE --> L
```

Key property: every client derives the *same* podium from the same `GpOver` payload and renders the ceremony **locally** — no shared cinematic clock, matching how the rest of netplay already agrees on state.

## Phased build order

### Phase 0 — HUD timer (DIAGNOSED, small fix)
The clock is absent because **vanilla Versus hides it by design**: [`render_hud_timer`](../src/render_objects.c:2796) opens with `if ((gModeSelection != 2) && (gModeSelection != 3))` — 2 == VERSUS. Net races run Versus ([`NetPuppet.cpp:954`](../src/engine/network/NetPuppet.cpp:954)), so the draw is skipped. All other gates pass for a net race: `init_hud` runs (both entry paths reach `setup_race`), `playerHUD[0]` is the 1P layout, `lapCount < D_8018D320` holds mid-race, and the timer *content* (`someTimer = gCourseTimer*100` in `func_8005CB60`) updates in every mode. Fix = relax that one gate to allow VERSUS when `NetplaySessionActive()` (render_objects.c already includes race_logic.h). Battle stays hidden.

### Phase 1 — GP state + wire
- `NetSession`: add `enum SessionState::GpIntermission` (or a `mGpActive` flag + `mGpTrackList`, `mGpPointsBySlot[kMaxPlayers]`, `mGpRaceIndex`).
- `kProtocolVersion` 12 → 13. Add packets: `GpStart` (track-hash list + points table + reset), extend use of existing `StartPayload` (already carries `trackId`/`gameMode`) and `ResultPayload` (fill in `standings`). Add `GpOver` (final standings, winner slot).
- Host `StartGrandPrix(name, trackHashes, cpuCount)`: send `GpStart` to all, then `StartPayload` for track 0.

### Phase 2 — race-end → points, host-authoritative  *(owner: CPU fillers score too — full grid competes)*
- Points are keyed by **CHARACTER**, literally the owner's rule "the points stick to Luigi, not to the player": a CPU filler wearing Luigi can lead the championship, a human who takes that kart over inherits Luigi's points, and the scoreboard prints a character name without knowing who drove it. The roster is locked for the whole GP (the lobby is only re-entered after the finale), so no two karts wear the same character across the sequence. `ResultPayload` carries `charOrder[place] = characterId`; the pure core is `GpAwardPoints` / `GpPlaceByChar` / `GpStandingsOrder` in NetProtocol.h (covered by `TestGrandPrixScoring`).
- At race end the host already holds the authoritative per-kart order (v12 `SyncRanks` arrays + `gPlayers[pid].characterId`); it maps that to `charOrder`, awards points (MK64 `8,6,5,4,3,2,1,1`), and broadcasts one `Result`. Every machine scores locally from that one packet, so totals can't diverge. A CPU can therefore WIN the championship — the podium shows that character, which is the intended comedy.
- **This closes roadmap item P3** ("race results flow", [`multiplayer-plan.md`](multiplayer-plan.md)): `PacketType::Result` is a dead wire today with zero game-side callers, so today a net race just falls into the vanilla per-machine results screen and `SessionState` stays `Racing` forever. Race-end interception and a shared exit are therefore part of GP work, not a separate project.
- Reuse the existing race-restart broadcast path ([`NetSession.cpp:275`](../src/engine/network/NetSession.cpp:275) already re-sends frozen `StartPayload`) to advance to the next GP track after a short intermission.

### Phase 3 — lobby UI (map list)
- [`MultiplayerWindow.cpp`](../src/port/ui/MultiplayerWindow.cpp:229): host already lists all registry tracks (incl. mods, `mk:podium_ceremony` filtered). Add a GP "map list" editor: host picks N tracks (2–8) in order, a "Start Grand Prix" button beside the existing "Start race".
- Guests see the chosen list read-only from `GpStart`.
- NetOverlay: show race standings *and* GP points during `GpIntermission`.

### Phase 4 — podium (spike, then gate)
- **Spike first**: on `GpOver`, every client sets `gCharacterIdByGPOverallRank[8]` from net standings, `gPlayerWinningIndex = winner`, loads `mk:podium_ceremony` with `gGamestate = ENDING` (reuse [`spawn_players.c:1240`](../src/spawn_players.c:1240) `func_8003CD78` path). Verify on both rigs that characters stand in GP order and it doesn't read save/cup state that netplay never populated.
- If clean → keep it. If it fights us → **fallback**: a GP scoreboard/winner panel in `NetOverlayWindow` (ImGui), and the ceremony becomes a stretch goal.
- After the podium/score, both machines return to `SessionState::Lobby` for another GP.

## Test / safety
- Extend [`tests/net_selfcheck.cpp`](../tests/net_selfcheck.cpp): points-table sum, standings→points mapping, GP-over winner/tie ordering (pure host bookkeeping — the part that must not be wrong).
- `build_check.bat` stays green; solo-ghost path should support a 1-human + CPU GP for single-machine testing.

## Status (2026-11-27): phases 0-3 + 4b implemented, podium spike pending
- Landed: timer fix; protocol v13 (GpStart/Result/GpOver + character-keyed scoring
  core, unit-tested); NetSession GP machine (host arms each next race through the
  proven hot-swap Start path after a 6 s intermission; `StartSeq()` drives the
  puppet layer's per-race re-entry so no lobby visit is needed between races);
  race_logic.c seams (`NetGpShouldExitToLobby` finale exit, `NetGpHolding` parks
  the per-machine results flow while waiting); lobby "Grand Prix" map list +
  Start Grand Prix; overlay points board; multiplayer-window final standings.
- **Finish-line closing timer (owner's rule)**: the FIRST kart across the line
  starts a countdown (default 120 s, host slider 30-300 s in the multiplayer
  menu, shipped to clients in `GpStartPayload.closeSeconds` and announced by the
  new `GpClose` packet). While it runs everyone keeps racing - the engine already
  supports this, a finished net race parks in `RACE_CALCULATE_RANKS` whose VERSUS
  branch still calls `update_race_position_data()`. When the host's clock expires
  it scores the race from the places the karts hold AT THAT MOMENT, so a racer
  that never improved is simply scored where it was. Points: 9/6/3/1 for 1st-4th,
  nothing from 5th down.
  Trigger is read from the lap bookkeeping (`gLapCountByPlayerId[pid]` vs
  `gPlayers[pid].lapCount`, which is feed-written for puppets) rather than
  `gRaceState`, because a net race never enters `RACE_FINISHED`: the VERSUS
  branches that set it key on `gPlayerCountSelection1` == 2/3/4 and netplay always
  races as a one-player field. Consequently the GP finale seam lives ABOVE the
  `switch (gRaceState)` in `func_8028FCBC`, not inside `case RACE_FINISHED`.
- Remaining sharp edge: puppets' `lapCount` is written from the driver's 20 Hz
  feed, so a guest that disconnects mid-final-lap shows as a non-finisher and
  will be scored by position when the timer expires. Acceptable (that is exactly
  the behaviour asked for); a dedicated per-kart "finished" flag on the wire is
  the upgrade path if it ever misbehaves.
- **Three fixes after the owner's 2-rig run:**
  1. *Championship in the top-left box*: the per-character points table moved out of
     its own bottom-left window into `##NetRankList` as its own block. It lists the
     whole grid from race 1, not just characters that have scored, because the live
     grid is registered via `GpRegisterChar` (local-only - both machines spawn the
     same field, so they derive the same set with no wire traffic).
  2. *Times only appeared for CPU karts*: the finish scan keyed on
     `PLAYER_CINEMATIC_MODE`, which `func_8028EF28` raises only on its HUMAN and
     CPU branches - and `UpdatePuppets` strips `PLAYER_CPU` from guest-driven
     karts, so those were never flagged as finishing (and `gPlayers[].lapCount`
     is no substitute because this layer overwrites it from the puppet feed). Now
     it reads `gLapCountByPlayerId` directly (the engine's own crossing counter,
     never touched by the net layer, verified to run for puppets because the v12
     progress ranks - built from the same counter - already rank puppets
     correctly).
  3. *Countdown fired at the start of track 2*: a GP advance bumps `StartSeq` and
     runs `OnRaceStart` while the PREVIOUS race's scene is still loaded, still in
     RACE_CALCULATE_RANKS, still holding karts whose lap counters are at full
     distance - so the scan tripped instantly. Fixed by an explicit arm latch: a
     race only counts finishes once `gRaceState == RACE_IN_PROGRESS` AND every live
     kart's `gLapCountByPlayerId` is <= 0 (scene init sets it to -1, so a fresh
     grid always qualifies and a stale one never does). Ceiling: if a scene ever
     came up with a stale counter above zero the race would never arm and never
     score; the upgrade path is a per-kart finished flag owned by each driver.
- **Finish board + countdown (owner ask)**: the host records every kart that
  crosses the line (`GpFinish`: character + race clock in centiseconds) and mirrors
  the list to clients, so both screens show the identical "Finished" block at the
  bottom of the left overlay box - place, character, time, points. Place is simply
  arrival order. A big centred `FINISH LINE CLOSES IN n` banner runs for all
  players during the closing window. `ProvideRaceResult` scores finishers by
  ARRIVAL ORDER first, then the stragglers by progress, so the points column the
  board promises can never disagree with what gets awarded.
- **Mid-session joiners get GP state replayed** (owner report: countdown/times/
  points missing only for clients that JOIN or REJOIN a running session). Root
  cause: `GpStart` is the only packet that sets a client's `mGpActive`, it is
  broadcast exactly once at Start Grand Prix, and every client-side GP handler
  (GpClose / GpFinish / Result) early-returns without that flag - while racing
  itself keeps working because the track rides in on `Start`. Fix:
  `NetSession::SendGpSnapshot(peer)` replays the whole GP picture to one peer -
  GpStart extended with `raceIndex` + per-character totals, a GpClose carrying the
  REMAINING seconds when a timer runs, and the full GpFinish log in arrival order.
  Called from AdmitSpectator, from HandleTakeover (fresh copy at the moment they
  become a driver), from HandleHello when the session sits in a GP intermission,
  and per spectator at each AdvanceGpRace (spectators skip HandleStart, so the
  race-index-carrying Start never reaches them).
- The GP race index now rides on every `StartPayload` (`gpRaceIndex`, kNoSlot
  outside a GP) and clients ADOPT it in HandleStart. Before this, `mGpRace++`
  happened only in the host's AdvanceGpRace, so a client's board read "race 1/N"
  for the entire event even without any join involved.
- **Joiner's lap bookkeeping teleports with the kart** (owner report: taking over
  a CPU on the final lap closed the finish line instantly). `update_player_path_
  completion` (code_80005FD0.c) counts a crossing PURELY positionally - playerZ
  past gPathStartZ relative to gPreviousPlayerZ[pid]. The handoff placement jumps
  the kart mid-track while the joiner's fresh scene still had a grid-shaped
  gPreviousPlayerZ and a -1 lap counter, so the engine fabricated a crossing the
  kart never drove; from lap 3 that reads as finishing and the host closed the
  line. ApplyPendingHandoff now seeds gLapCountByPlayerId[0] = handoff.lap and
  gPreviousPlayerZ[0] = the placed Z right beside the pose fields it already
  teleports - the next frame's crossing test compares the new position against
  itself. Side effect wanted: lapCount and gLapCountByPlayerId start in sync, so
  func_8028EF28's sync stops dragging the joiner's lapCount toward a fresh 0, and
  their own finish (lapCount == 3) now fires normally.
- **Join crash in OLakitu::Activate fixed** (owner report after the lap-seed
  change; sk-join log 2026-11-28: exception 0xc0000005, this=NULL, stack
  CM_ActivateSecondLapLakitu -> OLakitu::Activate). `World::Lakitus` is a
  std::unordered_map and all four CM_Activate*Lakitu entry points dereferenced
  `Lakitus[playerId]` - operator[] INSERTS a null for a missing kart and crashes
  on it. Lakitu only exist for this machine's screen-mode players and only from
  RACE_STAGING on, while on a netplay field the engine's lap announcements run
  for karts that have none (a joiner's kart enters the scene already on lap 2,
  and the lap-seed fix makes the HUD state machine announce that lap during
  scene load, before the starter Lakitu spawns). All four sites now look the kart
  up and skip when absent, and CM_SpawnStarterLakitu treats a null entry as
  missing so a previously poisoned row self-heals. The null-deref was always
  there; the lap seeding merely made the announcement reachable for joiners.
- **Finale board on the menu screen** (owner: "it just goes back to title
  screen"). The scoreboard existed only inside Settings > Multiplayer, which is
  closed when the quit-to-menu transition lands on the title screen - so the
  finale was technically there and completely unseen. NetOverlay now draws the
  final standings centred and gold-bordered on the foreground draw list whenever
  a net GP has concluded and the session is still up (rows reuse GpStandings +
  the surviving grid roster to name the DRIVER, not just the character; hint
  line points at Settings > Multiplayer for the next GP or Leave). Gated out
  while a GP is active or a race is running, so it never shadows the in-race
  box. The full mk:podium_ceremony cinematic (gGamestate = ENDING, built around
  single-machine standings) remains the gated phase-4a spike.
- **Finisher rank freeze** (owner: "after passing the finish line, do not change
  the rank in bottom left anymore"): both machines re-derived every rank from
  live progress each frame, and a finished kart - now CPU-driven - keeps
  accruing progress, so the badges kept shuffling after crossings. New
  `PlaceFinishers` (NetProtocol.h, next to NormalizeRanks/PlaceAtHostRanks)
  pins each finisher to its ARRIVAL index - the number the Finished board
  already promised - and lets the survivors slide into the free places in
  order; SyncRanks runs it before writing the rank arrays, so the vanilla
  badge (which reads gGPCurrentRaceRankByPlayerId/currentRank, plus its
  D_8018CF98 copy made after NetSyncRanks) and the overlay both freeze.
  Self-check: `TestPlaceFinishers`.
- **Overlay scales with the window** (owner: ranking box and finale "always has
  the same size no matter the window size"): the boxes scaled only with the
  UI-scale setting baked into the font, and their ImGui::Text rows stayed at
  that size. New `WindowScale()` (work height / 600, clamped 1..3, times the
  font factor) drives the layout, and every row in the rank box, championship
  and finale is now drawn through `ImDrawList::AddText(font, fs, ...)` (with
  matching `TextW`/`LineH` measurement and cursor-advance Dummies) so TEXT
  grows too. `DrawFinishCountdown` got the same factor.
- **Podium ceremony for netplay** (phase 4a, owner wanted ceremony THEN score,
  and no disconnect): the GP finale now quits to gGotoMode = ENDING instead of
  straight to the start menu. race_logic.c calls NetFillPodiumCeremony() on the
  transition frame - it seeds gCharacterIdByGPOverallRank from the session's
  final standings (points-first, unused characters padded), so
  setup_podium_ceremony builds the real mk:podium_ceremony arena with the top
  four of the actual GP on the steps, identical on both machines. A net
  ceremony has no engine-owned ending, so NetPuppet::Tick holds it for 15 s
  (or A/START to skip) then opens the ceremony's own gGotoMenu gate back to the
  start menu. The session was never torn down (mState = Lobby, sockets open),
  so everyone lands back in the live lobby automatically and the host can
  start the next race or GP from Settings > Multiplayer immediately. The
  overlay's gold standings board waits behind the finale (CeremonyPending()
  gate) so the score is shown AFTER the ceremony, not over it.
- Podium spike (phase 4a): SHIPPED. Two follow-ups resolved in this pass.
  (1) "ceremony cut short / never gets the trophy": the ceremony is entirely
  FRAME-DRIVEN (gCutsceneShotTimer, the fireworks actorTimer, and the
  CheepCheep-jump -> trophy-drop object state machines all tick once per
  rendered frame). Every wall-clock hold (15 s / 30 s / 45 s) raced ahead of
  that animation on this uncapped port and cut it before the fish dropped the
  trophy. Fixed by counting the hold in CEREMONY FRAMES: NetPuppet::Tick (runs
  every frame in push_frame) counts mCeremonyFrames while gGamestate==ENDING
  and releases at kCeremonyHoldFrames=2050 (top-three cutscene shots 0-7 =
  1735 frames + ~315 of the endless winner-hold). Frame-locked, so it plays
  out fully and identically at any fps. Unskippable: the ceremony loop pins
  its own gate while NetCeremonyLoopPinned() holds, func_8009CE64's ceremony
  branch is guarded by NetCeremonyHolding(); both drop only for the net
  layer's 4-frame exit. The top-3 rank clamp added mid-debug was REMOVED:
  forcing every net machine into the bronze band made a 3rd-place host and a
  4th-place client BOTH play the 3rd-place cutscene and read "congrats, 3rd
  place" (owner LAN report). Each machine now plays vanilla's ceremony for
  ITS OWN placing - func_802818BC resolves D_802874D8.unk1D from the shared
  gCharacterIdByGPOverallRank, so 3rd gets the bronze medal drop and 4th gets
  the drive-away variant, congrats text included.
  (2) "two songs overlap into the main menu": the ceremony plays TWO sequence
  players (buildup on player 0, 1st-3rd/4th-8th fanfares on player 1). Going
  straight to gGotoMenu skipped vanilla's audio teardown (func_8028FBD4 ->
  func_800CA330(25)+func_800CA388(25)), so both award themes kept playing over
  the menu music. The net release now calls those same two fades first.
  (3) "host shows no final standings" (three builds chasing this): the
  finale draw lives in NetOverlayWindow::Draw, whose FIRST line was
  `if (!IsVisible())` - the per-machine gMultiplayer.Overlay toggle. A host
  that had the netplay HUD off never reached the finale at all, while the
  client (HUD on) always did - the asymmetry was a window setting, not
  session state. The finale now draws BEFORE the visibility gate (a game
  event, not an HUD preference), and its eligibility reads only the LOCAL
  gGamestate (skip while RACING/ENDING/CREDITS) instead of session mState +
  the puppet ceremony flag, which had host-only lifecycle timing.
  Upgraded while in there: the finale is now a per-map recap - standings
  header, then per race a "Map N - <track name>" block with each place,
  driver, crossing time (dashes when the closing timer placed the kart) and
  the points it paid (places 1-4 + a collapsed tail; archived at
  GpAwardCharOrder, the one per-race scoring path both machines run).
  Dismissal is now HOLD-any-button ~1.2 s (held gControllers[].button, not
  presses) with the hint line under the table; a tap can never eat the board.
  Ending congrats cup title: gCupNames[0] renamed "2 girls 1 cup" (owner).
  (4) "points don't reset after a GP then a new versus": by design the GP
  scoreboard (mGpTracks/mGpPoints/mGpFinishers) survives GpOver so the
  finale can print its map recap - but the mid-race panels and the settings
  scoreboard gated on GpNumRaces() != 0 (track-list size, permanent), so the
  dead GP's points board, finished board and "Grand Prix: N races" label
  followed every later net race. Fix: mid-race panels gate on GpActive();
  finale board AND the settings "Grand Prix result" close behind a new
  mGpEndStartSeq watermark (stamped at AdvanceGpRace/HandleGpOver, i.e. the
  symmetric GP-end; every later Start bumps StartSeq identically on both
  machines, so the chapter closes at the same race on both screens). New
  per-machine CVar gMultiplayer.GpRevealPoints (Settings > Multiplayer
  "Reveal points during the GP", default ON) hides the live points panel +
  finished board entirely for a points-reveal-at-the-end GP; scoring and
  the finale are untouched, and no packet changed (display-only).
  (5) "leave as host, start a new game still shows last game's players; the
  join sees only itself": the ROOT is that a finished race never returns the
  session to Lobby. RaceSceneLive() reads mState==Racing, and the ONLY seam
  that ever set mState back to Lobby is ConsumeGpExitToLobby(), consumed
  inside race_logic.c's scene loop (race_logic.c:889). A plain net race (no
  GP) has no such seam at all, and a GP whose scene exits by any other route
  skips it too - so the session parks in Racing/GpIntermission permanently.
  Everything downstream rots: wantLobbyFeed needs mState==Lobby so the 250 ms
  roster heartbeat stops (a joiner that arrives gets one Welcome-time snapshot
  and then nothing = "sees only itself"), and StartRace/StartGrandPrix both
  refuse a non-Lobby state, so "start a new race" silently no-ops and the old
  roster/points stay on screen ("last game's players"). Three fixes: (a) new
  NetPuppet::Tick scene watchdog - gGamestate is the authority on whether THIS
  machine is standing on a menu, so once it has genuinely been INSIDE the race
  scene (mSceneEntered latch, survives the GP hot-swap track load) and then
  sits off-scene for 2.5 s, call the new NetSession::ReturnToLobby() (restores
  Lobby, clears the exit flag, host re-sends a snapshot immediately). (b)
  HostGame/JoinGame no longer silently refuse when already in a session: they
  Leave() first, so clicking Host/Join again genuinely starts over instead of
  staying on the previous session. (c) the mid-race panels and the settings
  scoreboard gate on GpActive()/the watermark from (4), so a stale roster or
  dead GP can never ride into a new game.
  (6) "join a GP mid-race: point list only shows my own character until the
  track ends": the board lists exactly the GP participation set (mGpPresent),
  and that set was NEVER replicated. GpRegisterChar (the live grid, run when
  a race arms) is deliberately local-only - its comment assumed "both
  machines spawn the same grid, so they derive the same set", which is only
  true for machines that were connected WHEN the race armed. A mid-race
  joiner's GP snapshot (BeginGp) seeded presence from pointsByChar != 0, so
  a joiner of a GP that had not scored yet got an empty set (only its own
  kart once its own first Result landed); the next Result healed it, matching
  "after the track all works fine". Protocol v15: GpStartPayload carries
  presentMask (bit per character, kNumCharacters == 8), SendGpSnapshot packs
  the host's live set, BeginGp restores it verbatim. Self-check:
  TestGrandPrixRoundTrips asserts the mask byte.

## Explicit non-goals
- No changes to vanilla Grand Prix, cups, save data, or `grandPrixPoints`.
- Engine `gModeSelection` stays `VERSUS` for every net race (this is what keeps the risky engine GP flow out of netplay).
- No battle-mode points; single mode for now.
