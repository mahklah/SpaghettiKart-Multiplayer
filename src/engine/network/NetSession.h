#pragma once

// Game-facing multiplayer state machine. Runs entirely on the game thread;
// TcpTransport::Tick() shuttles bytes to/from the IO thread.
//
// Host owns the authoritative lobby roster and race lifecycle; clients only
// ever send Hello/Ready/Select/State/Event and receive everything else.

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "NetFeed.h"
#include "TcpTransport.h"

namespace SK::Net {

enum class Role : uint8_t { Offline, Host, Client };
// GpIntermission: a Grand Prix race has finished and the next one is armed. Both
// machines stay in a race scene (the hot-swap path already handles loading a new
// track underneath a live race) so the session never needs the engine's lobby.
// BattleResultHold: a Battle has ended but its frozen scene stays loaded until
// the host starts another one. This keeps players out of the main menu.
enum class SessionState : uint8_t { Offline, Lobby, Racing, GpIntermission, BattleResultHold };

struct NetSlot {
    bool used = false;
    bool isLocal = false;
    int peer = -1; // transport peer id
    char name[kMaxNameLen] = "";
    uint8_t ready = 0;
    uint8_t character = 0;
    // v10: host-authoritative "a live AI kart stands on this free row and no
    // one has claimed it", so a spectator's take-over list matches what the
    // host can actually hand over. Only populated while a race runs.
    uint8_t takeable = 0;
};

// Latest snapshot received for a remote slot, with arrival time for
// interpolation by the kart-puppet layer.
struct RemoteState {
    StatePayload snap{};
    uint64_t lastUpdateMs = 0;
    bool valid = false;
};

// Relayed item events, drained by the game side each frame.
struct RemoteItemEvent {
    EventPayload ev{};
};

class NetSession {
public:
    static NetSession& Instance();

    // ---- UI entry points ----
    bool HostGame(const std::string& playerName, uint16_t port = kDefaultPort);
    bool JoinGame(const std::string& ip, const std::string& playerName, uint16_t port = kDefaultPort);
    // Single-client debug: Host role without sockets; Tick() feeds a synthetic
    // ghost snapshot (slot 1 orbiting the local kart) through the same remote
    // state seam the real transport uses, so the puppet path is testable alone.
    void StartSoloTest(const std::string& playerName);
    bool IsSoloTest() const { return mSoloTest; }
    void Leave();
    // Voluntary-exit notification (P4a): sends the Bye packet to the host with
    // a reason, so the host releases the slot BEFORE the TCP teardown is
    // noticed. Called from Leave() on a client; no-op on host/offline.
    void SendBye(const char* reason);
    // Returns false when another player already locked this character.
    bool SetCharacter(uint8_t character);
    bool IsCharacterTaken(uint8_t character, uint8_t exceptSlot) const;
    // Rename this machine's slot in the live lobby. Host: updates slot 0 and
    // rebroadcasts. Client: sends a Rename packet; the host writes it into the
    // sender's slot and rebroadcasts, so every machine sees the new name without
    // a rejoin. No-op when offline.
    void SetPlayerName(const char* name);
    void StartRace(); // host only
    // Host only: begin a Grand Prix - a fixed sequence of Versus races scored by
    // character (see the GP block in NetProtocol.h). Broadcasts GpStart then
    // starts race 0. The lobby UI owns the track-picker; hashes must be FNV-1a of
    // the resource name, the same id SelectedTrack() uses.
    void StartGrandPrix(const std::vector<uint32_t>& trackHashes);

    // ---- Battle (v25) ----
    // The current race mode. GrandPrix is the legacy "normal Versus race" value
    // (0) every existing Start stamps; Battle (1) selects the net Battle on one of
    // the four arenas. SetGameMode is the host's lobby intention, adopted by
    // guests through Lobby snapshots and carried on every Start (including the
    // mid-race Takeover replay) so every machine builds the same mode.
    GameMode GetGameMode() const { return mGameMode; }
    bool IsBattleMode() const { return mGameMode == GameMode::Battle; }
    void SetGameMode(GameMode mode); // host only, lobby intention
    // Host only: arm a Battle on the currently selected arena. Lobby state only;
    // refuses while a Grand Prix is active and refuses when the selected track is
    // not one of the four battle arenas. Broadcasts Start(gameMode = Battle).
    void StartBattle();
    // Host seam: the host owns every kart's balloon count, so it alone names the
    // final order and broadcasts the elimination order and result stats.
    bool BattleResultHold() const { return mState == SessionState::BattleResultHold; }
    void HostFinishBattle(const BattleOverPayload& result);
    uint8_t BattleParticipantMask() const;
    // Battle match clock: independent of the race finish-line closing timer.
    bool BattleTimerActive() const { return mBattleTimerActive; }
    uint32_t BattleTimerRemainingMs() const;
    bool BattleTimerExpired() const;
    uint16_t BattleSeconds() const { return mBattleTimerDurationSeconds; }
    void SetBattleSeconds(uint16_t seconds);
    void HostBeginBattleTimer();

    uint32_t BattleAliveCentiseconds(uint8_t slot) const {
        return slot < kMaxPlayers ? mBattleAliveCentiseconds[slot] : 0;
    }
    int8_t BattleBalloonsRemaining(uint8_t slot) const {
        return slot < kMaxPlayers ? mBattleBalloonsRemaining[slot] : -1;
    }
    // Result visible on both machines once BattleOver/HandleBattleOver landed.
    bool BattleResultValid() const { return mBattleResultValid; }
    uint8_t BattleWinnerSlot() const { return mBattleWinnerSlot; }
    uint8_t BattleElimCount() const { return mBattleElimCount; }
    uint8_t BattleElimSlot(uint8_t index) const {
        return index < mBattleElimCount && index < kMaxPlayers ? mBattleElimOrder[index] : kNoSlot;
    }
    uint8_t BattleOrderCount() const { return mBattleOrderCount; }
    uint8_t BattleOrderSlot(uint8_t index) const {
        return index < mBattleOrderCount && index < kMaxPlayers ? mBattleOrderSlots[index] : kNoSlot;
    }
    // v26 Battle hit feed: per-kart hits LANDED, keyed by lobby slot, plus the
    // match-wide total. Reset on a fresh Battle arm/Start and Leave; counted on
    // every machine from the relayed BattleHit event (and the local emit).
    void AddBattleHit(uint8_t attackerSlot);
    uint8_t BattleHitCount(uint8_t slot) const { return slot < kMaxPlayers ? mBattleHits[slot] : 0; }
    uint8_t BattleHitTotal() const { return mBattleHitTotal; }
    // The hit feed is always enabled. Legacy wire fields remain for protocol
    // compatibility and are ignored.
    // race_logic.c seam: true once when the Battle result has been decided and
    // this machine's race scene should drop back to the live lobby. Mirrors
    // ConsumeGpExitToLobby (one-shot flag; flips mState to Lobby). Bugfix round
    // 5: the flip is HELD for the timed win ceremony (wait -> big "X WINS" ->
    // wait -> menu); BattleWinBannerActive() says when the banner is on screen.
    bool ConsumeBattleExitToLobby();
    void EnterBattleResultHold();
    bool BattleWinBannerActive() const;
    uint64_t BattleResultMs() const { return mBattleWinMs; }
    // Character ids are captured from the engine before the race scene resets.
    // -1 means no captured character for this slot.
    int8_t BattleResultCharacter(uint8_t slot) const {
        return slot < kMaxPlayers ? mBattleResultCharacters[slot] : -1;
    }
    void SetBattleResultCharacter(uint8_t slot, uint8_t character) {
        if (slot < kMaxPlayers && character < kNumCharacters) {
            mBattleResultCharacters[slot] = (int8_t) character;
        }
    }
    // Ghost-bomb reset propagation: a kart that became a ghost bomb tagged someone
    // and vanished (func_8008FC1C). The owner emits; the host relays; every peer
    // clears the matching puppet's ghost state via ConsumeBattleGhost.
    void BroadcastBattleGhost(uint8_t slot);
    bool ConsumeBattleGhost(uint8_t& outSlot);

    // ---- Grand Prix (v13) ----
    bool GpActive() const { return mGpActive; }
    uint64_t GpResultMs() const { return mGpResultMs; }
    uint8_t GpRaceIndex() const { return mGpRace; }
    uint8_t GpNumRaces() const { return (uint8_t) mGpTracks.size(); }
    uint32_t GpTrackHash(uint8_t race) const { return race < mGpTracks.size() ? mGpTracks[race] : 0; }
    uint32_t GpPointsByChar(uint8_t character) const {
        return character < kNumCharacters ? mGpPoints[character] : 0;
    }
    // Characters that have scored at least once (== took part in the GP).
    bool GpCharPresent(uint8_t character) const;
    // Register a character as taking part in this GP, so the championship board can
    // list it at zero points from race 1 instead of only after it first scores.
    // Local bookkeeping only - no wire traffic: both machines spawn the same grid,
    // so they derive the same set.
    void GpRegisterChar(uint8_t character) {
        if (mGpActive && character < kNumCharacters) {
            mGpPresent[character] = true;
        }
    }
    // Championship order (highest total first, ties by characterId). Same
    // computation on every machine from the same Result packets.
    uint8_t GpStandings(uint8_t outOrder[kNumCharacters]) const;
    // Host seam: serialize the race that just ended as a finish order per place
    // (characterId, kNoSlot-padded). Filled by NetPuppet from the authoritative
    // v12 rank arrays; the session awards points and broadcasts one Result.
    void SetResultProvider(std::function<void(ResultPayload&)> fn) { mResultProvider = std::move(fn); }
    // Called by the puppet layer on the host when its local race has finished.
    // Scores the race, sends Result, and arms the next GP track (or GpOver).
    void HostFinishGpRace();
    // True while a race is live OR a GP race has just finished and the next track
    // is being armed. The scene stays loaded across a GP intermission (the next
    // track is hot-swapped underneath it), so the puppet layer and the snapshot
    // emitter stay switched on for the whole Grand Prix.
    bool RaceSceneLive() const {
        return mState == SessionState::Racing || mState == SessionState::BattleResultHold ||
               (mGpActive && mState == SessionState::GpIntermission);
    }
    // True during that GP pause between races: everyone sits on the finished race
    // briefly, so the engine's single-player results flow must stay switched off.
    bool GpHolding() const { return mGpActive && mState == SessionState::GpIntermission; }
    // Closing window: the first kart has crossed the line and everyone still on
    // track has until the deadline to improve their place. Host runs the clock
    // alone; clients just display the countdown GpClose announced.
    bool GpClosing() const { return mGpClosing; }
    uint32_t GpCloseRemainingMs() const;
    uint16_t GpCloseSeconds() const { return mGpCloseSeconds; }
    void SetGpCloseSeconds(uint16_t s) {
        if (mRole == Role::Host && s > 0) {
            mGpCloseSeconds = s;
        }
    }
    // Host seam: the first kart finished. Starts the closing window and tells
    // everybody. Repeated calls while it runs are no-ops.
    void HostBeginGpClose();
    // Host seam: one more kart crossed the line at race time gCourseTimer.
    // Appends it to the finish order and broadcasts it, so both screens list the
    // same "already in" board with the same times and points.
    void HostRecordGpFinish(uint8_t character, uint32_t timeCs);
    // Already-finished karts in crossing order (index == place, so the points
    // column is just the GP points table). Valid on host and clients.
    uint8_t GpFinishCount() const { return (uint8_t) mGpFinishers.size(); }
    uint8_t GpFinishChar(uint8_t index) const {
        return index < mGpFinishers.size() ? mGpFinishers[index].first : kNoSlot;
    }
    uint32_t GpFinishTimeCs(uint8_t index) const {
        return index < mGpFinishers.size() ? mGpFinishers[index].second : 0;
    }
    // Points a kart has banked by having crossed Nth (0-based): the GP table,
    // readable on both machines so the board can show the number while the race
    // is still being decided behind it.
    uint8_t GpPointsForPlace(uint8_t place) const { return place < kMaxPlayers ? mGpPointsTable[place] : 0; }
    // Per-race archives for the finale's map-by-map summary. Both machines run
    // GpAwardCharOrder exactly once per race (host locally, client from the same
    // Result payload), and each call archives that race's finish order - the
    // final place of every character AND the crossing times of the karts that
    // actually crossed before the closing timer - keyed by race index. Survives
    // the per-race mGpFinishers wipe, so the finale can replay every map.
    uint8_t GpRacesPlayed() const { return (uint8_t) mGpRaceOrders.size(); }
    // Final place (0-based) of a character in race `race`, or kNoSlot if the
    // race is not archived / the character did not take part.
    uint8_t GpRacePlaceOfChar(uint8_t race, uint8_t character) const {
        return race < mGpRaceOrders.size() && character < kNumCharacters ? mGpRaceOrders[race][character]
                                                                        : kNoSlot;
    }
    // Crossing time (gCourseTimer x 100) of a character in race `race`; 0 when
    // the kart never crossed (placed by the closing timer instead).
    uint32_t GpRaceTimeCs(uint8_t race, uint8_t character) const {
        return race < mGpRaceFinishTimes.size() && character < kNumCharacters ? mGpRaceFinishTimes[race][character]
                                                                               : 0;
    }
    const ResultPayload* GpCurrentResult() const {
        return mGpHasCurrentResult ? &mGpCurrentResult : nullptr;
    }
    uint32_t GpRaceLapTimeCs(uint8_t race, uint8_t character, uint8_t lap) const {
        return race < mGpRaceLapTimes.size() && character < kNumCharacters && lap < 3
                   ? mGpRaceLapTimes[race][character][lap]
                   : 0;
    }
    uint8_t GpBattleHits(uint8_t race, uint8_t character) const {
        return race < mGpRaceHitCounts.size() && character < kNumCharacters ? mGpRaceHitCounts[race][character] : 0;
    }
    int8_t GpBattleBalloons(uint8_t race, uint8_t character) const {
        return race < mGpRaceBalloons.size() && character < kNumCharacters ? mGpRaceBalloons[race][character] : -1;
    }
    uint32_t GpBattleAliveCentiseconds(uint8_t race, uint8_t character) const {
        return race < mGpRaceAliveCentiseconds.size() && character < kNumCharacters
                   ? mGpRaceAliveCentiseconds[race][character]
                   : 0;
    }
    // StartSeq as it stood the moment the Grand Prix ended. A finale is history
    // the instant any further race starts on the same session: StartSeq counts
    // every armed race identically on both machines (host StartRace, client
    // HandleStart), so StartSeq() > GpEndStartSeq() means "a race happened
    // after the GP" and the finale should close its book.
    uint32_t GpEndStartSeq() const { return mGpEndStartSeq; }
    // Counts armed races (each Start sent or received). The puppet layer re-runs
    // its race-entry setup whenever this bumps, which is what hot-swaps the next
    // GP track underneath the live scene.
    uint32_t StartSeq() const { return mStartSeq; }
    // True once after the GP's final Result/GpOver lands. race_logic.c consumes it
    // at the point where a net race would otherwise drop into the single-player
    // results screen, and drives the engine's own quit-to-menu transition; the
    // session flips itself back to Lobby (clients on GpOver, host right after).
    bool ConsumeGpExitToLobby();
    // Both sides: this machine's race scene is provably gone (it sits on a
    // menu) while the session still says Racing. A plain net race has no
    // scene seam that restores the lobby state, so without this the session
    // stays parked in Racing forever after a non-GP race ends: the lobby
    // heartbeat stops (rosters rot), Start refuses to arm, and new joiners
    // get the spectator/reject path instead of a slot.
    void ReturnToLobby();
    // AI filler karts spawned into unclaimed grid rows (host decision, sent
    // with Start so every machine agrees on the field). Clamped to the number
    // of free rows.
    void SetCpuCount(uint8_t n);
    uint8_t CpuCount() const { return mCpuCount; }
    uint8_t RaceCpuCount() const { return mRaceCpuCount; }
    // v23 CC speed (host-authoritative): the CC value (50..1000, tenths) every
    // machine adopts for THIS race. Host-only setter; guests receive it on Start
    // and race at the host's speed. Default 150 = vanilla CC_150.
    void SetCcSpeed(float cc);
    float CcSpeed() const { return mCcSpeed; }

    // Track the host intends to race on, FNV-1a of the resource name so the
    // id survives different custom-content load orders between peers.
    void SetSelectedTrack(uint32_t trackHash);
    uint32_t SelectedTrack() const { return mTrackHash; }
    uint32_t RaceTrackHash() const { return mTrackHash; } // authoritative after Start
    uint32_t RaceSeed() const { return mRaceSeed; }

    // ---- game thread ----
    void Tick(); // drain transport, run state machine; call every frame

    // Race plumbing: game registers a provider called at ~30 Hz to serialize
    // the local kart, and consumes remote states/events once racing.
    void SetStateProvider(std::function<StatePayload()> fn) { mStateProvider = std::move(fn); }
    // Host only: serialize the AI filler karts that occupy unclaimed grid slots
    // so guests puppet them too, instead of running their own diverging AI.
    void SetFillerProvider(std::function<void(std::vector<StatePayload>&)> fn) {
        mFillerProvider = std::move(fn);
    }
    // Solo test only: synthetic snapshot for ghost slot 1, injected into the
    // same mRemote seam a real State packet uses.
    void SetGhostProvider(std::function<StatePayload()> fn) { mGhostProvider = std::move(fn); }
    // Host only: race rank (0..7) of the kart whose snapshots ride lobby slot
    // `slot`, from the host's authoritative progress order (v12). The session
    // stamps it into every State packet the host emits or relays, so clients
    // rank the field identically instead of sorting on finish-line history they
    // do not have for karts that only exist as puppets on their machine.
    void SetRankProvider(std::function<uint8_t(uint8_t slot)> fn) { mRankProvider = std::move(fn); }
    // Last host-stamped rank for a lobby slot (kNoRank until a stamp lands).
    uint8_t RankOfSlot(uint8_t slot) const { return slot < kMaxPlayers ? mStampedRank[slot] : kNoRank; }
    bool ConsumeRemoteState(uint8_t slot, RemoteState& out); // pops if fresher than out
    bool ConsumeItemEvent(RemoteItemEvent& out);
    void BroadcastItemEvent(const EventPayload& ev); // client -> host (host relays)

    // Client-server Phase 0: the game registers a provider that snapshots THIS
    // machine's controller state, and the session ships it to the host at the same
    // cadence as State. Host logs it only for now (mInputProvider is never read on
    // the host send path); the authoritative sim starts consuming it in Phase 1.
    // Kept on the same ~33 Hz seam as State so the two align and Phase 1 is a
    // read-site change, not a new transport path.
    void SetInputProvider(std::function<InputPayload()> fn) { mInputProvider = std::move(fn); }
    // Host, client-server Phase 1: the freshest InputPayload received for a slot, or
    // nullptr until the first packet lands. Non-consuming (NetApplyRemotePads reads it
    // every frame to replay held input). Slot must be < kMaxPlayers.
    const InputPayload* LatestInput(uint8_t slot) const {
        return (slot < kMaxPlayers && mInputHas[slot]) ? &mInputBySlot[slot] : nullptr;
    }
    // True once at least one Input packet has arrived for a slot AND the pad is not a
    // stale idle (the driver is present enough to hand physics to). Phase 1 keys the
    // host's "stop puppeting, drive from the pad" decision on this, so a slot with a
    // driver who has not sent input yet is still puppeted/owned as before.
    bool HasLiveInput(uint8_t slot) const { return slot < kMaxPlayers && mInputHas[slot]; }

    // Pause is host-authoritative: the host calls BroadcastPause() when its own
    // gIsGamePaused flips; guests consume mPendingPause in their tick glue and
    // mirror it. Guests cannot pause locally (input guard in race_logic.c).
    void BroadcastPause(bool paused);
    bool ConsumeHostPause(bool& paused);

    // Mid-race join (v9): the host hands a newcomer one of its AI filler karts.
    // The game registers a provider that snapshots that kart (and removes its
    // held item actor, whose twin the joiner re-grants through its own window).
    // Return payload.slot = kNoSlot to reject the join (no handable kart there).
    void SetHandoffProvider(std::function<HandoffPayload(uint8_t slot)> fn) {
        mHandoffProvider = std::move(fn);
    }
    // v10: pure, side-effect-free probe the host calls each Lobby heartbeat to
    // fill a free row's "takeable" flag for spectators. Must NOT mutate the kart
    // (unlike SetHandoffProvider, which strips its held item); it only reports
    // whether a live kart stands on that row and which character it wears.
    void SetTakeableProbe(std::function<bool(uint8_t slot, uint8_t& outChar)> fn) {
        mTakeableProbe = std::move(fn);
    }
    // v10 spectator -> host: take over the live AI kart on that grid row.
    void RequestTakeover(uint8_t slot);
    // Client connected while a race runs, watching until it picks a kart.
    bool IsSpectator() const { return mRole == Role::Client && mSpectating; }
    // Guest side: the briefing for our own slot, consumed once by NetPuppet.
    bool ConsumeHandoff(HandoffPayload& out) {
        if (!mHasHandoff) {
            return false;
        }
        out = mHandoff;
        mHasHandoff = false;
        return true;
    }

    // Bitmask of slots occupied when the race started (v9). The grid layout -
    // which free rows hold filler karts, which spare characters they wear -
    // must derive from this, never from the live roster: a mid-race joiner
    // shifts the live roster but not the grid everyone is already racing on.
    uint8_t StartMask() const { return mStartMask; }

    // Continuity while a mid-race joiner's scene is still loading: the host
    // keeps broadcasting its AI filler kart for that row until the joiner's
    // own first State packet lands.
    uint8_t MidRaceMask() const { return mMidRaceMask; }
    // Client that received a Start whose startMask does not include its own
    // slot: a mid-race join. The puppet layer holds the race scene back until
    // the Handoff lands, so the character table and spawn use the briefing.
    bool AwaitingHandoff() const { return mAwaitHandoff; }
    bool MidRaceAdmitted(uint8_t slot) const {
        return slot < kMaxPlayers && (mMidRaceMask & (uint8_t) (1u << slot)) != 0;
    }
    uint64_t LastStateMs(uint8_t slot) const {
        return slot < kMaxPlayers ? mRemote[slot].lastUpdateMs : 0;
    }
    // Client-server Phase 2: whether the CURRENT race is host-authoritative. The
    // host sets this before StartRace (it owns every kart's physics and broadcasts
    // the field); a client adopts it from the Start packet. Declared rather than
    // inferred because a client cannot tell the two modes from traffic: the host
    // normally relays a guest's own State back to it, so "I have a pose for my
    // slot" is true either way - only the stamp says whether that pose is
    // authoritative. Offline / puppet mode / pre-start it is false.
    bool ClientServerRace() const { return mClientServerRace; }
    void SetClientServerMode(bool on) { mClientServerRace = on; }

    // Free rows the host can hand to a spectator right now (v10). Host answers
    // by probing its own karts; clients answer from the takeable flags that ride
    // in the roster feed. Also what the host stamps into each Lobby snapshot.
    uint32_t TakeableFlags() const;
    bool IsRowTakeable(uint8_t slot) const;
    bool HasTakeableKart() const;

    // ---- inspection (UI / kart puppet layer) ----
    Role GetRole() const { return mRole; }
    SessionState GetState() const { return mState; }
    uint8_t LocalSlot() const { return mLocalSlot; }
    const NetSlot& Slot(uint8_t i) const { return mSlots[i]; }
    const char* StatusMessage() const { return mStatus; }
    // Lost-the-host notice. It deliberately does NOT live in the status line:
    // a client reacts to the dropped connection by calling Leave(), and Leave()
    // overwrites mStatus with "Offline" in the same frame, so the one message
    // the player actually needs was always erased before it could be read. This
    // notice survives Leave() and expires on its own; 0 means "nothing set".
    const char* DisconnectNotice() const { return mDisconnectNotice; }
    uint64_t DisconnectNoticeMs() const { return mDisconnectNoticeMs; }
    uint8_t NumOccupiedSlots() const;

private:
    NetSession() {
        ResetStampedRanks(); // 0 would render as "1st" before the first stamp
        for (int8_t& character : mBattleResultCharacters) {
            character = -1;
        }
    }

    void HandleEvent(NetEvent& ev);
    void HandleHello(int peer, const HelloPayload& p);
    void HandleWelcome(const WelcomePayload& p);
    void HandleLobby(const LobbyPayload& p);
    void HandleStart(const StartPayload& p);
    void HandleState(const StatePayload& p);
    void HandleEventPacket(const EventPayload& p);
    void HandleSelect(int peer, const SelectPayload& p);
    // Host: a client renamed its slot (lobby name edit). Writes the new name into
    // the sender's slot and rebroadcasts the roster.
    void HandleRename(int peer, const RenamePayload& p);
    // Host: a client said Bye (voluntary Leave). Same slot release as the
    // PeerDisconnected path, plus the reason in the log; the kart hand-back to
    // AI rides the existing used->unused flip in NetPuppet::UpdatePuppets.
    void HandleBye(int peer, const ByePayload& p);
    void HandleHandoff(const HandoffPayload& p);
    void AdmitSpectator(int peer, const HelloPayload& p); // v10: no slot until they pick
    void HandleTakeover(int peer, const TakeoverPayload& p);
    // Host: log one client's controller packet. Phase 0 is deliberately a no-op on
    // gameplay; it attributes the packet to the SENDER's slot (never the slot the
    // packet claims), which is the validation Phase 1 will depend on.
    void HandleInput(int peer, const InputPayload& p);
    void HandleGpStart(const GpStartPayload& p);
    void HandleResult(const ResultPayload& p);
    void HandleGpOver(const GpOverPayload& p);
    void HandleGpClose(const GpClosePayload& p);
    void HandleGpFinish(const GpFinishPayload& p);
    void HandleBattleOver(const BattleOverPayload& p);
    void HandleBattleTimer(const BattleTimerPayload& p);
    void HandleBattleGhost(const BattleGhostPayload& p, int peer);
    // Host: common Start-payload builder shared by StartRace and StartBattle
    // (grid freeze, seed, CPU clamp, CC speed/client-server stamps, StartSeq).
    void ArmRaceHost(GameMode mode);
    // Store a BattleOver result on either machine and arm the exit seam.
    void ApplyBattleOver(const BattleOverPayload& p);
    void ResetBattleResult();
    // Host: replay the GP picture (snapshot + live closing timer + finish log of
    // the current race) to ONE peer that joined a running session. Called from
    // AdmitSpectator and from HandleHello during a GP intermission.
    void SendGpSnapshot(int peer);
    void SendBattleTimerSnapshot(int peer);
    // Score one race locally from a finish order (host and clients run the exact
    // same arithmetic on the same data, so standings cannot diverge).
    void GpAwardCharOrder(const ResultPayload& res, bool awardPoints = true);
    // Host: freeze the GP bookkeeping for a new sequence.
    void BeginGp(const GpStartPayload& p);
    // Arm race mGpRace + 1 through the normal Start broadcast, or end the GP.
    void AdvanceGpRace();

    template <typename T>
    void SendPacket(int peer, PacketType type, const T& payload) {
        mTransport.SendTo(peer, Pack(type, payload));
    }
    void SendLobbySnapshot();
    void FillRosterView(FeedSlot (&out)[kMaxPlayers]) const;
    void SetStatus(const char* msg);
    int8_t FindFreeSlot() const;
    uint8_t FirstFreeCharacter(uint8_t exceptSlot) const;
    int8_t SlotOfPeer(int peer) const;
    uint8_t CountPlayers() const;

    TcpTransport mTransport;
    Role mRole = Role::Offline;
    SessionState mState = SessionState::Offline;

    NetSlot mSlots[kMaxPlayers];
    uint8_t mLocalSlot = kNoSlot;
    GameMode mGameMode = GameMode::GrandPrix;
    int mHostPeer = 0; // client: the single peer id is 0
    uint32_t mRaceSeed = 0;
    uint32_t mTrackHash = 0;
    uint32_t mStartSeq = 0; // bumped on every armed race (Start sent or received)
    uint8_t mCpuCount = kMaxPlayers - 1;
    // Frozen for the current race. Participant and result mapping must not use
    // a lobby setting changed by a later join while the race is in progress.
    uint8_t mRaceCpuCount = kMaxPlayers - 1;
    float mCcSpeed = 150.0f; // v23: host-chosen CC speed for the current race
    uint64_t mLastStateSendMs = 0;
    uint64_t mLastInputSendMs = 0; // client: cadence of the Input packet (Phase 0)
    bool mClientServerRace = false; // this race is host-authoritative (Phase 2)
    // Host, Phase 0 diagnostics: per-slot last sequence number and packet count, so
    // the log can show arrival order and drop gaps without a separate tool.
    uint32_t mInputLastSeq[kMaxPlayers] = { 0 };
    uint32_t mInputCount[kMaxPlayers] = { 0 };
    std::function<InputPayload()> mInputProvider; // client, filled by NetPuppet
    // Host, client-server Phase 1: the freshest InputPayload per slot, replayed
    // onto gControllers every pad-refresh until a newer packet lands (held input
    // such as accelerate must persist across the frames between packets). NetPuppet
    // reads these in NetApplyRemotePads; unused entirely while gNetClientServer is
    // off, so the shipped puppet path is untouched.
    InputPayload mInputBySlot[kMaxPlayers];
    bool mInputHas[kMaxPlayers] = { false };
    bool mSoloTest = false;
    bool mHasPendingPause = false;
    uint8_t mPendingPaused = 0;
    uint8_t mStartMask = 0;  // occupied slots at race start (v9 grid freeze)
    uint8_t mMidRaceMask = 0; // slots admitted while Racing (v9 continuity)
    HandoffPayload mHandoff{};
    bool mHasHandoff = false;
    bool mAwaitHandoff = false; // client: Start seen, Handoff not yet
    bool mMidRaceJoin = false;  // client: our slot was free when the race started
    bool mSentRealState = false; // client: first real (non-sentinel) State sent
    bool mSpectating = false;    // client: watching a running race, slot not yet claimed
    std::function<HandoffPayload(uint8_t)> mHandoffProvider; // host, filled by NetPuppet
    std::function<bool(uint8_t, uint8_t&)> mTakeableProbe;   // host, filled by NetPuppet
    std::map<int, std::string> mSpectatorNames;              // host: peer -> name, pre-takeover
    std::function<StatePayload()> mGhostProvider; // solo test, filled by NetPuppet
    std::function<uint8_t(uint8_t slot)> mRankProvider; // host, filled by NetPuppet
    uint8_t mStampedRank[kMaxPlayers];                  // last rank seen per slot

    // Battle bookkeeping (v25). Balloons/fade/ghost flags ride the State
    // snapshots; only the match end is host-arbitrated and mirrored through one
    // BattleOver packet (same shape as the GP Result/GpOver pair). The result
    // outlives the race scene so the overlay can show it in the lobby, until the
    // next Start wipes it.
    bool mBattleExitToLobby = false;
    uint64_t mBattleWinMs = 0; // NowMs when BattleOver landed (win-ceremony clock)
    bool mBattleTimerActive = false;
    uint64_t mBattleTimerEndMs = 0;
    uint16_t mBattleTimerDurationSeconds = kBattleDefaultSeconds;
    uint16_t mBattleTimerSeconds = kBattleDefaultSeconds;
    bool mBattleResultValid = false;
    int8_t mBattleResultCharacters[kMaxPlayers];
    uint8_t mBattleWinnerSlot = kNoSlot;
    uint8_t mBattleElimCount = 0;
    uint8_t mBattleElimOrder[kMaxPlayers] = {};
    uint8_t mBattleOrderCount = 0;
    uint8_t mBattleOrderSlots[kMaxPlayers] = {};
    uint32_t mBattleAliveCentiseconds[kMaxPlayers] = {};
    int8_t mBattleBalloonsRemaining[kMaxPlayers] = {};
    uint8_t mBattleHits[kMaxPlayers] = {};
    uint8_t mBattleHitTotal = 0;
    std::deque<uint8_t> mBattleGhostQueue;

    // Grand Prix bookkeeping. Host owns mGpTracks/mGpRace/mGpPoints and mirrors
    // them to clients through GpStart + one Result per race, so both sides can
    // draw an identical scoreboard without any extra traffic.
    bool mGpActive = false;
    uint64_t mGpResultMs = 0;
    ResultPayload mGpCurrentResult{};
    bool mGpHasCurrentResult = false;
    std::vector<uint32_t> mGpTracks;
    uint8_t mGpRace = 0;
    uint8_t mGpPointsTable[kMaxPlayers] = { 0 };
    uint32_t mGpPoints[kNumCharacters] = { 0 };
    bool mGpPresent[kNumCharacters] = { false };
    std::function<void(ResultPayload&)> mResultProvider; // host, filled by NetPuppet
    uint64_t mGpNextRaceMs = 0; // host: when to arm the next GP race
    bool mGpExitToLobby = false; // either side: leave the race scene for the lobby
    uint32_t mGpEndStartSeq = 0; // StartSeq when the GP ended (finale shelf-life)
    bool mGpClosing = false;     // first kart finished; mGpCloseEndMs is the deadline
    uint64_t mGpCloseEndMs = 0;
    uint16_t mGpCloseSeconds = kGpDefaultCloseSeconds;
    // Crossed-the-line log for the current race, in crossing order: index 0 is the
    // winner. Built by the host and mirrored to clients through GpFinish, so the
    // "already finished" board and its times are identical on both machines.
    std::vector<std::pair<uint8_t, uint32_t>> mGpFinishers; // character, timeCs
    // Finished-race archives (one entry per race, indexed by race): final place
    // per character (kNoSlot = did not take part) and crossing time per character
    // (0 = placed by the closing timer, not a real time). Written by
    // GpAwardCharOrder, the single scoring path both machines run per race.
    std::vector<std::array<uint8_t, kNumCharacters>> mGpRaceOrders;
    std::vector<std::array<uint32_t, kNumCharacters>> mGpRaceFinishTimes;
    std::vector<ResultPayload> mGpRaceResults;
    std::vector<std::array<std::array<uint32_t, 3>, kNumCharacters>> mGpRaceLapTimes;
    std::vector<std::array<uint8_t, kNumCharacters>> mGpRaceHitCounts;
    std::vector<std::array<int8_t, kNumCharacters>> mGpRaceBalloons;
    std::vector<std::array<uint32_t, kNumCharacters>> mGpRaceAliveCentiseconds;
    void ResetStampedRanks() {
        for (uint8_t& r : mStampedRank) {
            r = kNoRank;
        }
    }
    void ApplyRankStamp(StatePayload& p); // host: stamp from provider, remember it

    RemoteState mRemote[kMaxPlayers];
    std::deque<RemoteItemEvent> mItemEvents;

    std::function<StatePayload()> mStateProvider;
    std::function<void(std::vector<StatePayload>&)> mFillerProvider;
    std::deque<NetEvent> mEventQueue;
    char mStatus[128] = "Offline";
    void SetDisconnectNotice(const char* msg);
    char mDisconnectNotice[128] = "";
    uint64_t mDisconnectNoticeMs = 0; // steady ms when the host link dropped
    std::string mPlayerName = "Player";
};

} // namespace SK::Net
