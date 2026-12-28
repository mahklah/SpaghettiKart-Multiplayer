#include "NetSession.h"

#include "NetFeed.h"

#include <libultraship.h> // CVarGetInteger (host CPU-pick restore in HostGame)

#include <chrono>
#include <cstdio>
#include <cstring>

#include <spdlog/spdlog.h>

// Netplay Battle diagnostic bridges (implemented in NetPuppet.cpp): zero-cost
// guard first, then a [NetBattle] SPDLOG_WARN line. Same convention as
// NetLogKartContact / NetAudioLog.
extern "C" int NetBattleDebugEnabled(void);
extern "C" void NetBattleLog(const char* line);

namespace SK::Net {

namespace {

std::string ItemRuleConfigKey(uint8_t index) {
    return "gMultiplayer.ItemRule" + std::to_string(index);
}

uint64_t NowMs() {
    return (uint64_t) std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Host rejects guests whose mod content differs. P0 simplification: only the
// protocol version participates; the modset hash is carried but a zero hash
// on either side is treated as "don't check".
// ponytail: hash real o2r/mod list once the UI exposes it.
uint32_t LocalModsetHash() {
    return 0;
}

WelcomePayload MakeWelcome() {
    WelcomePayload welcome{};
    snprintf(welcome.version, sizeof(welcome.version), "%s", SPAGHETTI_VERSION);
    return welcome;
}

// Kart pose snapshots. Every field is 1-4 bytes and the payload is ~36 B, so one
// peer costs ~2 KB/s at this rate and the host's relay of a full 8-kart field
// stays under 20 KB/s - noise on a LAN, and the whole point is that a peer's pose
// is at most this many ms old on someone else's screen. The puppet's dead-
// reckoning lead is measured from consecutive packet deltas, so it shortens
// automatically with this number; nothing else keys off the cadence (no
// staleness/timeout threshold does).
// Race feed: pose snapshots use this interval. 33 ms (30 Hz)
// matched the N64 frame rate, but it is the number that decides two things players
// complain about: how stale a remote kart looks, and how wrong the overlap is when
// two karts separate themselves (each machine measures the OTHER kart one interval
// late, so they push by different amounts - "bumps are completely wrong when close").
// Halving it costs ~1 extra small packet per kart per 33 ms, which is noise on a LAN.
// Ceiling to know about: NetSession::Tick runs once per rendered frame, so on a
// machine holding 30 fps the real interval is still ~33 ms regardless of this value.
constexpr uint64_t kStateIntervalMs = 16;  // ~60 Hz snapshots
constexpr uint64_t kLobbyIntervalMs = 250; // lobby heartbeat
// ponytail: retry window is intentionally short; a client should not remain in
// a dead race scene indefinitely. Upgrade to transport-level reconnect if needed.
constexpr uint64_t kReconnectWindowMs = 5000;
constexpr uint64_t kReconnectIntervalMs = 1000;

// A rank is only meaningful for a live grid row; the provider is allowed to
// report kNoRank and anything outside 0..7 is normalised to it.
uint8_t ClampRank(uint8_t r) {
    return r < kMaxPlayers ? r : kNoRank;
}

constexpr uint8_t kSoloGhostSlot = 1; // synthetic peer used by the solo test

} // namespace

NetSession& NetSession::Instance() {
    static NetSession instance;
    return instance;
}

// ------------------------------------------------------------- UI actions

void NetSession::SaveItemRulesToConfig() {
    for (uint8_t i = 0; i < kMaxItemRules; i++) {
        const std::string key = ItemRuleConfigKey(i);
        if (i < mItemRuleCount) {
            CVarSetString(key.c_str(), SerializeItemRule(mItemRules[i]).c_str());
        } else {
            CVarClear(key.c_str());
        }
    }
    CVarSave();
}

void NetSession::LoadItemRulesFromConfig() {
    ItemRule rules[kMaxItemRules] = {};
    uint8_t count = 0;
    for (uint8_t i = 0; i < kMaxItemRules; i++) {
        const std::string key = ItemRuleConfigKey(i);
        const char* text = CVarGetString(key.c_str(), "");
        ItemRule rule{};
        if (text[0] != '\0' && ParseItemRule(text, rule)) {
            rules[count++] = rule;
        } else if (text[0] != '\0') {
            SPDLOG_WARN("[NetSession] Ignoring invalid saved item rule at {}", key);
        }
    }
    SetItemRules(rules, count);
}

bool NetSession::HostGame(const std::string& playerName, uint16_t port) {
    // "Host game" while already hosting/joined means "start over": leave the old
    // session first (sockets closed, roster and points wiped, old peers notice).
    // The old silent no-op left the click sitting on the PREVIOUS session - the
    // owner's "new game still shows last game's players".
    if (mRole != Role::Offline) {
        Leave();
    }
    mPlayerName = playerName;
    if (!mTransport.StartHost(port)) {
        SetStatus("Failed to open port");
        return false;
    }
    mRole = Role::Host;
    mState = SessionState::Lobby;
    mLocalSlot = 0;
    memset(mSlots, 0, sizeof(mSlots));
    ResetStampedRanks();
    mSlots[0].used = true;
    mSlots[0].isLocal = true;
    mSlots[0].peer = -1;
    strncpy(mSlots[0].name, mPlayerName.c_str(), kMaxNameLen - 1);
    const int savedCharacter = CVarGetInteger("gMultiplayer.Character", 0);
    mSlots[0].character = (uint8_t) (savedCharacter >= 0 && savedCharacter < kNumCharacters ? savedCharacter : 0);
    if (NetBattleDebugEnabled()) {
        char line[160];
        snprintf(line, sizeof(line), "HostGame restore savedCharacter=%d slot0Character=%d",
                 savedCharacter, mSlots[0].character);
        NetBattleLog(line);
    }
    NetFeed::Instance().ResetShadow();
    // Restore the host's remembered CPU pick at the SOURCE of every hosting, so it
    // is correct the instant the lobby opens. Leave() above reset mCpuCount to
    // kMaxPlayers-1 (7), and the menu's restore latch is not a reliable place to
    // re-apply it (a same-process re-host kept the stale role and skipped the
    // restore, stranding the count at 7). Reading the CVar here - the one place
    // hosting always runs - makes the pick survive leave -> re-host regardless of
    // any UI state. SetCpuCount clamps to the free rows, so an over-large saved
    // value is safe.
    //
    // 0 is a LEGITIMATE pick (a solo host race), not "unset": the old `> 0` guard
    // skipped the restore for it, leaving mCpuCount at the 7 that Leave() reset it
    // to - the "re-host always shows 7 CPUs" bug, caught in the 2026-12-12 log.
    // Only the never-saved case (CVar absent) may fall through, and it falls
    // through to the same 7, which is the sensible default for a first-time host.
    {
        const int savedCpus = CVarGetInteger("gMultiplayer.CpuCount", -1);
        if (savedCpus >= 0) {
            SetCpuCount((uint8_t) savedCpus);
        }
    }
    const int savedBattleSeconds = CVarGetInteger("gMultiplayer.BattleSeconds", kBattleDefaultSeconds);
    SetBattleSeconds((uint16_t) (savedBattleSeconds >= 30 && savedBattleSeconds <= 600
                                     ? savedBattleSeconds
                                     : kBattleDefaultSeconds));
    const int savedResultSeconds = CVarGetInteger("gMultiplayer.ResultSeconds", kGpDefaultResultSeconds);
    SetGpResultSeconds((uint16_t) (savedResultSeconds >= 1 && savedResultSeconds <= 60
                                       ? savedResultSeconds
                                       : kGpDefaultResultSeconds));
    LoadItemRulesFromConfig();
    SetStatus("Hosting");
    return true;
}

bool NetSession::JoinGame(const std::string& ip, const std::string& playerName, uint16_t port) {
    // Same "start over" semantics as HostGame: re-joining cleanly replaces the
    // old session instead of silently doing nothing.
    if (mRole != Role::Offline) {
        Leave();
    }
    mPlayerName = playerName;
    mHostAddress = ip;
    mHostPort = port;
    mReconnectAttempts = 0;
    mReconnectStartedMs = 0;
    mNextReconnectMs = 0;
    if (!mTransport.ConnectTo(ip, port)) {
        SetStatus("Connection failed");
        return false;
    }
    mRole = Role::Client;
    mState = SessionState::Lobby;
    mLocalSlot = kNoSlot;
    memset(mSlots, 0, sizeof(mSlots));
    memset(mRemote, 0, sizeof(mRemote));
    ResetStampedRanks();
    NetFeed::Instance().ResetShadow();
    SetStatus("Connected, waiting for slot...");
    HelloPayload hello{};
    strncpy(hello.name, mPlayerName.c_str(), kMaxNameLen - 1);
    hello.protocol = kProtocolVersion;
    hello.modsetHash = LocalModsetHash();
    SendPacket(mHostPeer, PacketType::Hello, hello);
    return true;
}

void NetSession::StartSoloTest(const std::string& playerName) {
    if (mRole != Role::Offline) {
        return;
    }
    mPlayerName = playerName;
    mRole = Role::Host; // no sockets: Tick() skips Poll when solo
    mState = SessionState::Lobby;
    mLocalSlot = 0;
    mSoloTest = true;
    memset(mSlots, 0, sizeof(mSlots));
    ResetStampedRanks();
    mSlots[0].used = true;
    mSlots[0].isLocal = true;
    mSlots[0].peer = -1;
    strncpy(mSlots[0].name, mPlayerName.c_str(), kMaxNameLen - 1);
    mSlots[kSoloGhostSlot].used = true;
    mSlots[kSoloGhostSlot].character = 1; // Luigi, so it never shadows the local pick
    strncpy(mSlots[kSoloGhostSlot].name, "Ghost", kMaxNameLen - 1);
    SetStatus("Solo test: start to spawn the ghost puppet");
}

void NetSession::Leave() {
    if (mRole == Role::Offline) {
        return;
    }
    // P4a: tell the host we are leaving ON PURPOSE before the socket dies, so
    // it can release our slot (and hand the kart to an AI) without waiting for
    // TCP teardown detection. SendTo only QUEUES; plain Disconnect() joins the
    // IO thread and closes the sockets, which can drop the Bye that is still
    // sitting in sendBuf - the rig run of 2026-12-06 showed exactly that (the
    // host saw only PeerDisconnected, never a Bye). DisconnectFlushed waits
    // for the queue to drain (bounded), so the packet actually goes out.
    SendBye("left the game");
    mTransport.DisconnectFlushed();
    mRole = Role::Offline;
    mState = SessionState::Offline;
    mLocalSlot = kNoSlot;
    snprintf(mServerVersion, sizeof(mServerVersion), "unknown");
    NetFeed::Instance().ResetShadow();
    mSoloTest = false;
    mGhostProvider = nullptr;
    mResultProvider = nullptr;
    mGpActive = false;
    mLobbyGpTracks.clear();
    mGpTracks.clear();
    mGpRace = 0;
    mGpClosing = false;
    mGpCloseEndMs = 0;
    mGpFinishers.clear();
    memset(mGpPoints, 0, sizeof(mGpPoints));
    memset(mGpPresent, 0, sizeof(mGpPresent));
    mGameMode = GameMode::GrandPrix;
    mItemRuleCount = 0;
    memset(mItemRules, 0, sizeof(mItemRules));
    ResetItemAwards();
    ResetBattleResult();
    mBattleExitToLobby = false;
    mBattleGhostQueue.clear();
    mCpuCount = kMaxPlayers - 1;
    mHasPendingPause = false;
    mPendingPaused = 0;
    mHasHandoff = false;
    mStartMask = 0;
    mMidRaceMask = 0;
    mAwaitHandoff = false;
    mMidRaceJoin = false;
    mSentRealState = false;
    mSpectating = false;
    mSpectatorNames.clear();
    mHandoffProvider = nullptr;
    mTakeableProbe = nullptr;
    memset(mSlots, 0, sizeof(mSlots));
    memset(mRemote, 0, sizeof(mRemote));
    ResetStampedRanks();
    mItemEvents.clear();
    mReconnectStartedMs = 0;
    mNextReconnectMs = 0;
    mReconnectAttempts = 0;
    mHostAddress.clear();
    SetStatus("Offline");
}

bool NetSession::IsCharacterTaken(uint8_t character, uint8_t exceptSlot) const {
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (i != exceptSlot && mSlots[i].used && mSlots[i].character == character) {
            return true;
        }
    }
    return false;
}

bool NetSession::SetCharacter(uint8_t character) {
    if (mRole == Role::Client) {
        if (IsCharacterTaken(character, mLocalSlot)) {
            return false;
        }
        SelectPayload p{ character };
        SendPacket(mHostPeer, PacketType::Select, p);
        return true;
    }
    if (mRole != Role::Host || mLocalSlot == kNoSlot) {
        return false;
    }
    if (IsCharacterTaken(character, mLocalSlot)) {
        return false;
    }
    mSlots[mLocalSlot].character = character;
    SendLobbySnapshot();
    return true;
}

// Host is authoritative: it just writes its own slot. Clients ask and wait for
// the lobby snapshot to confirm, so the roster can never diverge.

void NetSession::StartRace() {
    // A Grand Prix entry chooses its rules from its map: race tracks use the
    // normal Versus path; the four arenas use Battle.
    ArmRaceHost(GameModeForTrack(mTrackHash));
}

// Shared host Start sender for both race kinds (v25). Freezes the grid mask,
// seed, CPU count and CC speed, bumps StartSeq and broadcasts. The mode stamp
// is what lets every machine pick the same engine gModeSelection before the
// scene is built - a Battle is just a Versus-shaped Start carrying gameMode = Battle.
void NetSession::ArmRaceHost(GameMode mode) {
    // A GP advance re-arms Start from GpIntermission: the machines are still
    // sitting in a race scene, which is exactly the case NetPuppet's hot-swap
    // path handles (gGotoMode = RACING), so no lobby visit is needed.
    const bool allowed = mState == SessionState::Lobby || mState == SessionState::BattleResultHold ||
                         (mGpActive && mState == SessionState::GpIntermission);
    if (mRole != Role::Host || !allowed) {
        return;
    }
    // Never leave the host's slider stranded above the number of free rows
    // (a guest may have joined after the last clamp).
    const uint8_t freeRows = (uint8_t) (kMaxPlayers - NumOccupiedSlots());
    if (mCpuCount > freeRows) {
        mCpuCount = freeRows;
    }
    StartPayload start{};
    start.gameMode = (uint8_t) mode; // 0 = Versus/GP race, 1 = Battle (v25)
    start.battleSeconds = mBattleTimerDurationSeconds;
    start.itemRuleCount = mItemRuleCount;
    memcpy(start.itemRules, mItemRules, sizeof(start.itemRules));
    start.trackId = mTrackHash;
    start.seed = (uint32_t) (NowMs() ^ 0x5EED);
    start.cpuCount = mCpuCount;
    mRaceCpuCount = start.cpuCount;
    uint16_t mask = 0;
    for (uint8_t s = 0; s < kMaxPlayers; s++) {
        if (mSlots[s].used) {
            mask |= (uint16_t) (1u << s);
        }
    }
    start.startMask = mask;
    mStartMask = mask; // v9: the grid layout everyone spawns on is frozen here
    mMidRaceMask = 0;   // fresh race, no mid-race admits yet
    // A fresh race starts with an empty "Finished" board on EVERY machine; the
    // clients drop their previous race's rows in HandleStart. (It used to be
    // cleared only between GP races, host-only, so a client entered race 2
    // still showing race 1's finish times - owner LAN report, 2026-11-28.)
    mGpFinishers.clear();
    ResetItemAwards();
    ResetBattleResult(); // a previous battle's board is history once a race arms
    mBattleTimerDurationSeconds = start.battleSeconds != 0 ? start.battleSeconds : kBattleDefaultSeconds;
    mBattleTimerSeconds = mBattleTimerDurationSeconds;
    mRaceSeed = start.seed;
    // Tell every machine which GP race it is arming (kNoSlot for a plain race).
    start.gpRaceIndex = mGpActive ? mGpRace : kNoSlot;
    // v23: stamp the host's CC speed. Tenths, clamped; 0 means "unset" and the
    // consumer treats it as 150 (vanilla CC_150).
    start.ccSpeedTenths = (uint16_t)(mCcSpeed * 10.0f);
    // Retained for protocol compatibility; the hit feed is always enabled.
    start.battleHitLog = 1;
    mGameMode = mode;
    mState = SessionState::Racing;
    mStartSeq++;
    auto bytes = Pack(PacketType::Start, start);
    mTransport.Broadcast(bytes, -1);
    SetStatus(mode == GameMode::Battle ? "Battle started" : "Race started");
    if (NetBattleDebugEnabled()) {
        char line[192];
        snprintf(line, sizeof(line), "Start role=%d mode=%d track=%08X seed=%08X mask=%02X cpus=%d seq=%u",
                 (int) mRole, (int) mode, mTrackHash, mRaceSeed, (unsigned) mask, (int) mCpuCount,
                 (unsigned) mStartSeq);
        NetBattleLog(line);
    }
}

// ---- Battle (v25) ------------------------------------------------------------
// Host-only intent: the lobby's mode selector writes here. Guests learn it from
// Lobby snapshots and from the Start packet that arms the race.
void NetSession::SetGameMode(GameMode mode) {
    if (mRole != Role::Host) {
        return;
    }
    if (mode == GameMode::Battle && mGpActive) {
        return; // a Grand Prix cannot become a Battle mid-sequence
    }
    if (mGameMode != mode) {
        mGameMode = mode;
        // A mode flip makes any per-mode board history stale: switching back to
        // Battle later must never resurrect a finished battle's result.
        ResetBattleResult();
        mBattleExitToLobby = false;
        SendLobbySnapshot();
    }
}

// Host only: arm a Battle on the selected arena. Refuses anything that is not
// one of the four battle arenas (a stale Versus/GP pick left over from a mode
// switch must never launch a battle on a course with no balloons/spawns).
void NetSession::StartBattle() {
    if (mRole != Role::Host || (mState != SessionState::Lobby && !BattleResultHold()) || mGpActive) {
        return;
    }
    if (!IsBattleArenaHash(mTrackHash)) {
        SPDLOG_WARN("[NetBattle] StartBattle refused: track hash {} is not a battle arena", mTrackHash);
        SetStatus("Pick a battle arena first");
        return;
    }
    // A Battle stamps the arena's own selected hash and always uses the host's
    // CPU pick; the mode is written by ArmRaceHost so the lobby snapshot, the
    // Start and the replay to mid-race joiners all agree on it.
    ArmRaceHost(GameMode::Battle);
}

uint32_t NetSession::BattleTimerRemainingMs() const {
    if (!mBattleTimerActive || mBattleTimerEndMs == 0) {
        return 0;
    }
    const uint64_t now = NowMs();
    return mBattleTimerEndMs > now ? (uint32_t) (mBattleTimerEndMs - now) : 0;
}

bool NetSession::BattleTimerExpired() const {
    return mBattleTimerActive && mBattleTimerEndMs != 0 && NowMs() >= mBattleTimerEndMs;
}

void NetSession::SetBattleSeconds(uint16_t seconds) {
    if (mRole == Role::Client) {
        return;
    }
    if (seconds < 30) {
        seconds = 30;
    } else if (seconds > 600) {
        seconds = 600;
    }
    mBattleTimerDurationSeconds = seconds;
    mBattleTimerSeconds = seconds;
    SendLobbySnapshot();
}

void NetSession::HostBeginBattleTimer() {
    if (mRole != Role::Host || mGameMode != GameMode::Battle || mState != SessionState::Racing ||
        mBattleTimerActive) {
        return;
    }
    mBattleTimerActive = true;
    mBattleTimerSeconds = mBattleTimerDurationSeconds;
    mBattleTimerEndMs = NowMs() + (uint64_t) mBattleTimerSeconds * 1000;
    if (!mSoloTest) {
        BattleTimerPayload payload{};
        payload.active = 1;
        payload.seconds = mBattleTimerSeconds;
        mTransport.Broadcast(Pack(PacketType::BattleTimer, payload), -1);
    }
    SetStatus("Battle timer running");
}

void NetSession::HandleBattleTimer(const BattleTimerPayload& payload) {
    // Start/GP snapshots own the configured duration. This packet mirrors only
    // the remaining countdown; it must not overwrite that duration.
    mBattleTimerSeconds = payload.seconds;
    mBattleTimerActive = payload.active != 0;
    mBattleTimerEndMs = mBattleTimerActive ? NowMs() + (uint64_t) mBattleTimerSeconds * 1000 : 0;
}

// Host seam: the host owns every kart's balloon count, so it alone declares the
// final order. Stores the result locally, then broadcasts one BattleOver.
void NetSession::HostFinishBattle(const BattleOverPayload& p) {
    if (mRole != Role::Host || mGameMode != GameMode::Battle || mState != SessionState::Racing) {
        return;
    }
    BattleOverPayload result = p;
    result.gpRaceIndex = mGpActive ? mGpRace : kNoSlot;
    result.elimCount = result.elimCount <= kMaxPlayers ? result.elimCount : (uint8_t) kMaxPlayers;
    result.orderCount = result.orderCount <= kMaxPlayers ? result.orderCount : (uint8_t) kMaxPlayers;
    if (result.orderCount == 0) {
        uint16_t participants = BattleParticipantMask();
        result.orderCount = BattleResultOrder(result, participants, result.orderSlots);
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        result.hitCounts[i] = mBattleHits[i];
    }
    ApplyBattleOver(result);
    if (!mSoloTest) {
        mTransport.Broadcast(Pack(PacketType::BattleOver, result), -1);
    }
    if (mGpActive) {
        // A Battle is another scored entry in the mixed GP. Use the same Result
        // packet as a race entry so host and clients calculate identical totals.
        ResultPayload gpResult{};
        gpResult.gpRaceIndex = mGpRace;
        for (uint8_t i = 0; i < kMaxPlayers; i++) {
            gpResult.charOrder[i] = kNoSlot;
        }
        for (uint8_t i = 0; i < result.orderCount; i++) {
            const uint8_t slot = result.orderSlots[i];
            const int8_t character = slot < kMaxPlayers ? mBattleResultCharacters[slot] : -1;
            gpResult.charOrder[i] = character >= 0 && character < (int8_t) kNumCharacters ? (uint8_t) character : kNoSlot;
        }
        // Do not award a malformed duplicate character twice in one entry.
        bool awarded[kNumCharacters] = {};
        for (uint8_t i = 0; i < kMaxPlayers; i++) {
            const uint8_t character = gpResult.charOrder[i];
            if (character >= kNumCharacters) {
                continue;
            }
            if (awarded[character]) {
                gpResult.charOrder[i] = kNoSlot;
            } else {
                awarded[character] = true;
            }
        }
        gpResult.hasBattleStats = 1;
        for (uint8_t i = 0; i < result.orderCount; i++) {
            const uint8_t slot = result.orderSlots[i];
            const uint8_t character = gpResult.charOrder[i];
            if (slot >= kMaxPlayers || character >= kNumCharacters) {
                continue;
            }
            gpResult.hitsByChar[character] = result.hitCounts[slot];
            gpResult.balloonsByChar[character] = result.balloonsRemaining[slot];
            gpResult.aliveCentisecondsByChar[character] = result.aliveCentiseconds[slot];
        }
        gpResult.nextRaceSeconds = mGpResultSeconds;
        GpAwardCharOrder(gpResult);
        mState = SessionState::GpIntermission;
        mGpClosing = false;
        mBattleTimerActive = false;
        mBattleTimerEndMs = 0;
        mGpNextRaceMs = NowMs() + (uint64_t) mGpResultSeconds * 1000;
        if (!mSoloTest) {
            mTransport.Broadcast(Pack(PacketType::Result, gpResult), -1);
        }
        SetStatus("Grand Prix entry done");
    } else {
        SetStatus("Battle over");
    }
    if (NetBattleDebugEnabled()) {
        char line[192];
        snprintf(line, sizeof(line), "HostFinishBattle winnerSlot=%d elimCount=%d order=%d gp=%d",
                 (int) result.winnerSlot, (int) result.elimCount, (int) result.orderCount, (int) mGpActive);
        NetBattleLog(line);
    }
}

uint16_t NetSession::BattleParticipantMask() const {
    uint16_t mask = mStartMask;
    if (mask == 0) {
        for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
            if (mSlots[slot].used) {
                mask |= (uint16_t) (1u << slot);
            }
        }
    }
    // CPU fillers occupy free rows in ascending order from the frozen start
    // mask. Do not use the live roster, which a mid-race join can change.
    const uint16_t startMask = mask;
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        uint8_t freeBefore = 0;
        for (uint8_t earlier = 0; earlier < slot; earlier++) {
            freeBefore += (startMask & (uint16_t) (1u << earlier)) == 0;
        }
        if (freeBefore < mRaceCpuCount) {
            mask |= (uint16_t) (1u << slot);
        }
    }
    return mask;
}

void NetSession::ApplyBattleOver(const BattleOverPayload& p) {
    mBattleResultValid = true;
    mBattleWinnerSlot = p.winnerSlot;
    mBattleElimCount = p.elimCount <= kMaxPlayers ? p.elimCount : (uint8_t) kMaxPlayers;
    mBattleOrderCount = p.orderCount <= kMaxPlayers ? p.orderCount : (uint8_t) kMaxPlayers;
    mBattleTimerActive = false;
    mBattleTimerEndMs = 0;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        mBattleElimOrder[i] = i < mBattleElimCount ? p.elimSlots[i] : kNoSlot;
        mBattleOrderSlots[i] = i < mBattleOrderCount ? p.orderSlots[i] : kNoSlot;
        mBattleBalloonsRemaining[i] = p.balloonsRemaining[i];
        mBattleAliveCentiseconds[i] = p.aliveCentiseconds[i];
    }
    // A GP Battle advances through the shared intermission. Only a standalone
    // Battle uses the standalone timed win ceremony and lobby exit.
    mBattleWinMs = mGpActive ? 0 : NowMs();
    mBattleExitToLobby = !mGpActive;
    if (NetBattleDebugEnabled()) {
        char line[192];
        snprintf(line, sizeof(line), "BattleOver applied role=%d winnerSlot=%d elimCount=%d",
                 (int) mRole, (int) mBattleWinnerSlot, (int) mBattleElimCount);
        NetBattleLog(line);
    }
}

void NetSession::ResetBattleResult() {
    mBattleResultValid = false;
    mBattleWinnerSlot = kNoSlot;
    mBattleElimCount = 0;
    mBattleOrderCount = 0;
    mBattleTimerActive = false;
    mBattleTimerEndMs = 0;
    mBattleTimerSeconds = mBattleTimerDurationSeconds;
    memset(mBattleElimOrder, 0, sizeof(mBattleElimOrder));
    memset(mBattleOrderSlots, 0, sizeof(mBattleOrderSlots));
    memset(mBattleAliveCentiseconds, 0, sizeof(mBattleAliveCentiseconds));
    memset(mBattleBalloonsRemaining, 0, sizeof(mBattleBalloonsRemaining));
    memset(mBattleResultCharacters, -1, sizeof(mBattleResultCharacters));
    // v26 Battle hit feed: a fresh race starts with zero hit counters on every
    // machine. ResetBattleResult is the common fresh-race seam (ArmRaceHost,
    // HandleStart, Leave, mode flip), so all machines agree from tick 0.
    memset(mBattleHits, 0, sizeof(mBattleHits));
    mBattleHitTotal = 0;
    // Bugfix round 2 (2026-12-19): stale ItemEvents survived race boundaries
    // (cleared only in Leave), so a late Equip/Use from the previous match was
    // replayed on the fresh race and spawned orbiting triple shells on a kart
    // at match start. Drop the queued events on every fresh-race seam.
    mItemEvents.clear();
    // Bugfix round 5: a fresh race retires the previous win ceremony too.
    mBattleWinMs = 0;
}

bool NetSession::BattleWinBannerActive() const {
    if (!mBattleResultValid || mBattleWinMs == 0) {
        return false;
    }
    const uint64_t now = NowMs();
    const uint64_t elapsed = now >= mBattleWinMs ? now - mBattleWinMs : 0;
    return BattleWinBannerWindow(elapsed);
}

void NetSession::AddBattleHit(uint8_t attackerSlot) {
    if (attackerSlot >= kMaxPlayers) {
        return;
    }
    if (mBattleHits[attackerSlot] < 255) {
        mBattleHits[attackerSlot]++;
    }
    if (mBattleHitTotal < 255) {
        mBattleHitTotal++;
    }
}

// Retained only for protocol compatibility: the hit feed is always enabled.

void NetSession::HandleBattleOver(const BattleOverPayload& p) {
    if (mGameMode != GameMode::Battle || (mGpActive && p.gpRaceIndex != mGpRace)) {
        return; // stale packet after a fresh entry or race reset
    }
    ApplyBattleOver(p);
    SetStatus(mGpActive ? "Grand Prix entry done" : "Battle over");
}

void NetSession::EnterBattleResultHold() {
    if (mRole == Role::Offline) {
        return;
    }
    mBattleExitToLobby = false;
    mState = SessionState::BattleResultHold;
}

bool NetSession::ConsumeBattleExitToLobby() {
    if (!mBattleExitToLobby) {
        return false;
    }
    // Bugfix round 5: hold the flip until the win ceremony has played out -
    // wait, big "X WINS", wait - then drop to the menu/lobby.
    if (mBattleWinMs != 0) {
        const uint64_t now = NowMs();
        const uint64_t elapsed = now >= mBattleWinMs ? now - mBattleWinMs : 0;
        if (!BattleWinExitWindow(elapsed)) {
            return false;
        }
    }
    mBattleExitToLobby = false;
    if (mState != SessionState::BattleResultHold) {
        mState = SessionState::Lobby;
    }
    return true;
}

// Ghost-bomb reset propagation. The owner machine emits when its ghost bomb
// reset (func_8008FC1C); the host relays and every peer clears the puppet.
void NetSession::BroadcastBattleGhost(uint8_t slot) {
    if (mRole == Role::Offline || mState != SessionState::Racing) {
        return;
    }
    if (mSoloTest) {
        mBattleGhostQueue.push_back(slot); // local observation for solo tests
        return;
    }
    BattleGhostPayload p{};
    if (mRole == Role::Host) {
        p.slot = slot;
        mBattleGhostQueue.push_back(slot); // host observes its own ghost pins too
        mTransport.Broadcast(Pack(PacketType::BattleGhost, p), -1);
    } else {
        p.slot = mLocalSlot; // a guest may only speak for its own kart
        SendPacket(mHostPeer, PacketType::BattleGhost, p);
    }
}

void NetSession::HandleBattleGhost(const BattleGhostPayload& p, int peer) {
    if (mRole == Role::Host) {
        const int8_t senderSlot = SlotOfPeer(peer);
        if (senderSlot < 0) {
            return; // unknown peer: drop
        }
        BattleGhostPayload relay{};
        relay.slot = (uint8_t) senderSlot;
        auto bytes = Pack(PacketType::BattleGhost, relay);
        mTransport.Broadcast(bytes, -1);
        mBattleGhostQueue.push_back(relay.slot);
    } else {
        mBattleGhostQueue.push_back(p.slot);
    }
}

bool NetSession::ConsumeBattleGhost(uint8_t& outSlot) {
    if (mBattleGhostQueue.empty()) {
        return false;
    }
    outSlot = mBattleGhostQueue.front();
    mBattleGhostQueue.pop_front();
    return true;
}

// v10: a client that connects while a race runs becomes a SPECTATOR. It gets a
// slot only when it picks a kart (HandleTakeover), so until then it receives
// nothing but roster snapshots - no scene build, no puppet, no phantom. The
// per-row "takeable" flags in those snapshots are what its Take-over list
// shows. Protocol/mod gates are identical to the lobby path.
void NetSession::AdmitSpectator(int peer, const HelloPayload& p) {
    WelcomePayload welcome = MakeWelcome();
    welcome.modsetHash = LocalModsetHash();
    welcome.slot = kNoSlot;
    if (p.protocol != kProtocolVersion) {
        SetStatus("Client protocol mismatch");
        SendPacket(peer, PacketType::Welcome, welcome);
        return;
    }
    if (p.modsetHash != 0 && welcome.modsetHash != 0 && p.modsetHash != welcome.modsetHash) {
        SetStatus("Client mod set mismatch");
        SendPacket(peer, PacketType::Welcome, welcome);
        return;
    }
    if (!HasTakeableKart()) {
        SetStatus("Race full, client rejected");
        SendPacket(peer, PacketType::Welcome, welcome); // spectating stays 0: rejected
        return;
    }
    const size_t nameLen = strnlen(p.name, kMaxNameLen - 1);
    mSpectatorNames[peer] = std::string(p.name, nameLen);
    welcome.spectating = 1;
    SendPacket(peer, PacketType::Welcome, welcome);
    SendLobbySnapshot(); // immediately, so the take-over list appears without waiting for a heartbeat
    SendGpSnapshot(peer); // GP state replay: see the function's comment
    SendBattleTimerSnapshot(peer);
    SetStatus("Spectator watching the race");
}

// v10: commit a spectator to the kart on the requested grid row. From here on
// this is the v9 mid-race join path verbatim: reserve the row, snapshot (and
// disarm) its AI kart through the handoff provider, then replay
// Welcome(slot) -> Start(frozen grid) -> Handoff so the joiner's scene builds
// the same table every other machine froze at race start.
void NetSession::HandleTakeover(int peer, const TakeoverPayload& p) {
    if (mRole != Role::Host || mState != SessionState::Racing || p.slot >= kMaxPlayers) {
        return;
    }
    auto it = mSpectatorNames.find(peer);
    if (it == mSpectatorNames.end() || !IsRowTakeable(p.slot)) {
        return; // not a registered spectator, or the row is not ours to hand
    }
    HandoffPayload handoff = mHandoffProvider(p.slot);
    if (handoff.slot != p.slot) {
        SendLobbySnapshot(); // the kart vanished (finished/reset); refresh the list
        SetStatus("That kart is gone, spectator list refreshed");
        return;
    }
    const uint8_t slot = p.slot;
    const std::string spectatorName = it->second;
    mSpectatorNames.erase(it);
    mSlots[slot].used = true;
    mSlots[slot].peer = peer;
    mMidRaceMask |= (uint16_t) (1u << slot); // host: keep its CPU broadcast until first State
    strncpy(mSlots[slot].name, spectatorName.c_str(), kMaxNameLen - 1);
    mSlots[slot].name[kMaxNameLen - 1] = 0;
    mSlots[slot].character = handoff.character; // they take over that kart, look included
    WelcomePayload welcome = MakeWelcome();
    welcome.modsetHash = LocalModsetHash();
    welcome.slot = slot; // spectating stays 0: they are a player from here
    SendPacket(peer, PacketType::Welcome, welcome);

    // Refresh the GP picture at the moment they become a driver: the copy sent at
    // spectate time may be a race out of date (totals, and the closing timer's
    // remaining seconds, both moved on while they watched).
    SendGpSnapshot(peer);

    StartPayload start{}; // replay of the frozen race parameters
    start.gameMode = (uint8_t) mGameMode;
    start.battleSeconds = mBattleTimerDurationSeconds;
    start.itemRuleCount = mItemRuleCount;
    memcpy(start.itemRules, mItemRules, sizeof(start.itemRules));
    start.trackId = mTrackHash;
    start.seed = mRaceSeed;
    start.cpuCount = mRaceCpuCount;
    start.startMask = mStartMask;
    start.gpRaceIndex = mGpActive ? mGpRace : kNoSlot;
    // v23: stamp the CC speed too, so a mid-race joiner races at the same speed
    // as everyone else instead of whatever its local config happens to say.
    start.ccSpeedTenths = (uint16_t)(mCcSpeed * 10.0f);
    // Retained for protocol compatibility; the hit feed is always enabled.
    start.battleHitLog = 1;
    SendPacket(peer, PacketType::Start, start);
    SendPacket(peer, PacketType::Handoff, handoff);
    // Replayed Start resets the old result/timer state on the joiner. Restore
    // the live remaining Battle time after that reset.
    SendBattleTimerSnapshot(peer);
    // Replayed Start resets the old result/timer state on the joiner. Restore
    // the live remaining Battle time after that reset.
    SendBattleTimerSnapshot(peer);
    SendLobbySnapshot(); // names/characters for the roster (and name tags)
    SetStatus("Player took over a kart mid-race");
}

// One bit per free row that currently holds a handable kart. The host reads
// its own karts through the probe (so a Takeover request is validated against
// the kart, never a spectator's stale view); a client reads the takeable flags
// the host stamped into the last roster snapshot.
uint32_t NetSession::TakeableFlags() const {
    uint32_t flags = 0;
    for (uint8_t s = 0; s < kMaxPlayers; s++) {
        bool canTake = false;
        if (!mSlots[s].used) {
            if (mRole == Role::Host) {
                uint8_t c = 0;
                canTake = mTakeableProbe && mTakeableProbe(s, c);
            } else {
                canTake = mSlots[s].takeable != 0;
            }
        }
        if (canTake) {
            flags |= 1u << s;
        }
    }
    return flags;
}

bool NetSession::IsRowTakeable(uint8_t slot) const {
    return slot < kMaxPlayers && (TakeableFlags() & (1u << slot)) != 0;
}

bool NetSession::HasTakeableKart() const {
    return TakeableFlags() != 0;
}

// --------------------------------------------------------------- per frame

void NetSession::Tick() {
    if (mRole == Role::Offline) {
        return;
    }
    const uint64_t tickNow = NowMs();
    if (mRole == Role::Client && mReconnectStartedMs != 0) {
        if (ReconnectWindowExpired(mReconnectStartedMs, tickNow, kReconnectWindowMs)) {
            char notice[128];
            snprintf(notice, sizeof(notice), "Disconnected from host after %u reconnect attempts",
                     (unsigned) mReconnectAttempts);
            SetDisconnectNotice(notice);
            Leave();
            return;
        }
        if (tickNow >= mNextReconnectMs) {
            if (mTransport.IsClient()) {
                // A socket without a Welcome response is not a successful rejoin.
                mTransport.Disconnect();
            } else {
                ++mReconnectAttempts;
                SetStatus("Reconnecting to host...");
                if (mTransport.ConnectTo(mHostAddress, mHostPort)) {
                    HelloPayload hello{};
                    strncpy(hello.name, mPlayerName.c_str(), kMaxNameLen - 1);
                    hello.protocol = kProtocolVersion;
                    hello.modsetHash = LocalModsetHash();
                    SendPacket(mHostPeer, PacketType::Hello, hello);
                    SetStatus("Reconnected to host, waiting for welcome...");
                }
            }
            mNextReconnectMs = tickNow + kReconnectIntervalMs;
        }
    }
    if (!mSoloTest) {
        mTransport.Poll(mEventQueue);
    }
    while (!mEventQueue.empty()) {
        NetEvent ev = std::move(mEventQueue.front());
        mEventQueue.pop_front();
        HandleEvent(ev);
    }

    uint64_t now = NowMs();

    if (mRole == Role::Host) {
        // Lobby heartbeat keeps clients in sync cheaply. During a race we keep
        // sending it ONLY while spectators are watching, so their take-over
        // list stays current as rows get claimed; drivers are not spammed.
        static uint64_t sLastLobby = 0;
        const bool wantLobbyFeed = mState == SessionState::Lobby ||
                                   (mState == SessionState::Racing && !mSpectatorNames.empty());
        if (wantLobbyFeed && now - sLastLobby > kLobbyIntervalMs) {
            sLastLobby = now;
            SendLobbySnapshot();
        }
        // Finish-line closing timer: when it expires the race is scored from the
        // places the karts hold AT THAT MOMENT (host's live progress ranks).
        if (mGpActive && mGpClosing && now >= mGpCloseEndMs) {
            HostFinishGpRace();
        }
        // GP intermission: hold on the results briefly, then arm the next track.
        if (mGpActive && mState == SessionState::GpIntermission && now >= mGpNextRaceMs) {
            AdvanceGpRace();
        }
    }
    // (No stuck-state watchdog here: only NetPuppet::Tick can see gGamestate,
    // and any recovery must know the race scene is really gone. See there.)

    if (mSoloTest && mState == SessionState::Racing && mGhostProvider &&
        now - mLastStateSendMs >= kStateIntervalMs) {
        // Same seam as a received State packet, no sockets involved.
        RemoteState& rs = mRemote[kSoloGhostSlot];
        rs.snap = mGhostProvider();
        rs.snap.slot = kSoloGhostSlot;
        rs.lastUpdateMs = now;
        rs.valid = true;
    }

    if (mState == SessionState::Racing && mStateProvider && now - mLastStateSendMs >= kStateIntervalMs) {
        mLastStateSendMs = now;
        StatePayload p = mStateProvider();
        if (p.slot == kNoSlot) {
            return; // sentinel: our kart is not spawned yet (scene still loading)
        }
        mSentRealState = true; // stop accepting the host's stand-in for our slot
        p.slot = mLocalSlot;
        if (mRole == Role::Host) {
            ApplyRankStamp(p); // v11: stamp our own kart's rank from our field
            auto bytes = Pack(PacketType::State, p);
            mTransport.Broadcast(bytes, -1); // host relays to every guest
            // AI filler karts ride the same snapshot seam so guests puppet the
            // host's traffic instead of simulating their own diverging AI.
            if (mFillerProvider) {
                std::vector<StatePayload> fillers;
                mFillerProvider(fillers);
                for (const StatePayload& f : fillers) {
                    StatePayload stamped = f;
                    ApplyRankStamp(stamped);
                    auto fbytes = Pack(PacketType::State, stamped);
                    mTransport.Broadcast(fbytes, -1);
                }
            }
        } else {
            SendPacket(mHostPeer, PacketType::State, p);
        }
    }

}

bool NetSession::ConsumeRemoteState(uint8_t slot, RemoteState& out) {
    if (slot >= kMaxPlayers || !mRemote[slot].valid) {
        return false;
    }
    out = mRemote[slot];
    mRemote[slot].valid = false; // consume (puppet layer applies + interpolates)
    return true;
}

bool NetSession::ConsumeItemEvent(RemoteItemEvent& out) {
    if (mItemEvents.empty()) {
        return false;
    }
    out = mItemEvents.front();
    mItemEvents.pop_front();
    return true;
}

int32_t NetSession::CurrentItemTimeMs() const {
    const uint64_t now = NowMs();
    if (mItemEpochMs == 0) {
        mItemEpochMs = now;
    }
    return (int32_t) (now - mItemEpochMs);
}

int32_t NetSession::ItemAwardTimeMs(uint8_t itemId, uint8_t slot) const {
    if (slot == kNoSlot) {
        return mItemAwardMs[itemId];
    }
    return slot < kMaxPlayers ? mItemSlotAwardMs[slot][itemId] : -1;
}

void NetSession::RecordItemAward(uint8_t itemId, uint8_t slot) {
    if (slot != kNoSlot && slot >= kMaxPlayers) {
        return;
    }
    const int32_t now = CurrentItemTimeMs();
    mItemAwardMs[itemId] = now;
    if (slot != kNoSlot) {
        mItemSlotAwardMs[slot][itemId] = now;
    }
}

void NetSession::ResetItemAwards() {
    mItemAwardMs.fill(-1);
    for (auto& slotAwards : mItemSlotAwardMs) {
        slotAwards.fill(-1);
    }
    mItemEpochMs = 0;
}

void NetSession::BroadcastItemAward(uint8_t itemId, uint8_t slot, uint8_t rank) {
    if (mRole == Role::Offline || mState != SessionState::Racing || slot >= kMaxPlayers ||
        (mRole == Role::Client && slot != mLocalSlot)) {
        return;
    }
    RecordItemAward(itemId, slot);
    EventPayload ev{};
    ev.type = (uint8_t) ItemEvent::Award;
    ev.slot = slot;
    ev.itemId = itemId;
    ev.targetSlot = kNoSlot;
    ev.extra = rank;
    BroadcastItemEvent(ev);
}

void NetSession::BroadcastItemEvent(const EventPayload& ev) {
    if (mState != SessionState::Racing) {
        return;
    }
    EventPayload relay = ev;
    // Guests may only ever speak for themselves, so their claim is replaced
    // with the slot the session assigned them. The host also serializes AI
    // filler karts, whose events legitimately carry someone else's slot.
    // Hit and Stow name the *reported owner* rather than the sender (the
    // victim emits for the puppet whose replica it touched), so their slot
    // must survive the relay untouched. BattleHit (v26) names the ATTACKER's
    // slot on purpose: the victim's owner machine is the only emitter for that
    // hit, so rewriting it to the victim's slot would corrupt the cause pair.
    // Consume (bugfix 2026-12-19) names the OWNER of the destroyed free item
    // for the same reason: the victim's machine detects the hit on its replica
    // and reports it, so rewriting it to the victim's slot made the owner's
    // machine look for the wrong kart and its real shell stayed on the field.
    if (mRole != Role::Host && ev.type != (uint8_t) ItemEvent::Hit &&
        ev.type != (uint8_t) ItemEvent::Stow && ev.type != (uint8_t) ItemEvent::BattleHit &&
        ev.type != (uint8_t) ItemEvent::Consume) {
        relay.slot = mLocalSlot;
    }
    if (mRole == Role::Host) {
        auto bytes = Pack(PacketType::Event, relay);
        mTransport.Broadcast(bytes, -1);
    } else if (mRole == Role::Client) {
        // Client proposals go to the host, which relays them once validated.
        SendPacket(mHostPeer, PacketType::Event, relay);
    }
}

void NetSession::BroadcastPause(bool paused) {
    if (mState != SessionState::Racing || mRole == Role::Offline) {
        return;
    }
    if (mSoloTest) {
        return; // nothing to tell: no peers, and the local flag is already set
    }
    PausePayload p{ paused ? 1 : 0 };
    auto bytes = Pack(PacketType::Pause, p);
    mTransport.Broadcast(bytes, -1);
}

bool NetSession::ConsumeHostPause(bool& paused) {
    if (!mHasPendingPause) {
        return false;
    }
    mHasPendingPause = false;
    paused = mPendingPaused != 0;
    return true;
}

// -------------------------------------------------------------- inspection

uint8_t NetSession::NumOccupiedSlots() const {
    uint8_t n = 0;
    for (const auto& s : mSlots) {
        if (s.used) {
            n++;
        }
    }
    return n;
}

// CPU filler karts keep distinct base characters. Human selections may duplicate
// the same base character in different color variants.
uint8_t NetSession::FirstFreeCharacter(uint8_t exceptSlot) const {
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        if (!IsCharacterTaken(c, exceptSlot)) {
            return c;
        }
    }
    return 0;
}

// -------------------------------------------------------------- internals

void NetSession::HandleEvent(NetEvent& ev) {
    switch (ev.kind) {
        case NetEvent::Kind::PeerConnected:
            SPDLOG_INFO("[Net] Peer {} connected", ev.peer);
            break;
        case NetEvent::Kind::PeerDisconnected: {
            SPDLOG_INFO("[Net] Peer {} disconnected", ev.peer);
            int8_t slot = SlotOfPeer(ev.peer);
            if (mRole == Role::Client) {
                if (mReconnectStartedMs == 0) {
                    // The old IO thread still has mRunning set after its client
                    // peer closes. Close it before ConnectTo() can retry.
                    mTransport.Disconnect();
                    mReconnectStartedMs = NowMs();
                    mNextReconnectMs = mReconnectStartedMs + kReconnectIntervalMs;
                    mReconnectAttempts = 0;
                    SetStatus("Connection lost; retrying...");
                }
                break;
            }
            if (slot != -1) {
                ReleaseOccupiedSlot((uint8_t) slot);
                SetStatus("A player left");
            }
            mSpectatorNames.erase(ev.peer); // a spectator that left before picking
            break;
        }
        case NetEvent::Kind::Packet:
            switch (ev.type) {
                case PacketType::Hello: {
                    HelloPayload p{};
                    if (mRole == Role::Host && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        if (mState == SessionState::Racing) {
                            AdmitSpectator(ev.peer, p); // v10: spectate, then pick a kart
                        } else {
                            HandleHello(ev.peer, p);
                        }
                    }
                    break;
                }
                case PacketType::Takeover: {
                    TakeoverPayload p{};
                    if (mRole == Role::Host && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleTakeover(ev.peer, p); // v10: spectator commits to a kart
                    }
                    break;
                }
                case PacketType::Handoff: {
                    HandoffPayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleHandoff(p);
                    }
                    break;
                }
                case PacketType::Welcome: {
                    WelcomePayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleWelcome(p);
                    }
                    break;
                }
                case PacketType::Lobby: {
                    LobbyPayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleLobby(p);
                    }
                    break;
                }
                case PacketType::Start: {
                    StartPayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleStart(p);
                    }
                    break;
                }
                case PacketType::State: {
                    StatePayload p{};
                    if (UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleState(p);
                    }
                    break;
                }
                case PacketType::Event: {
                    EventPayload p{};
                    if (UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleEventPacket(p, ev.peer);
                    }
                    break;
                }
                case PacketType::Select: {
                    SelectPayload p{};
                    if (mRole == Role::Host && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleSelect(ev.peer, p);
                    }
                }
                case PacketType::Rename: {
                    RenamePayload p{};
                    if (mRole == Role::Host && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleRename(ev.peer, p);
                    }
                    break;
                }
                case PacketType::Pause: {
                    PausePayload p{};
                    if (mRole == Role::Client && mState == SessionState::Racing &&
                        UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        mPendingPaused = p.paused;
                        mHasPendingPause = true;
                    }
                    break;
                }
                case PacketType::Result: {
                    ResultPayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleResult(p);
                    }
                    break;
                }
                case PacketType::GpStart: {
                    GpStartPayload p{};
                    const bool ok = UnpackPayload(ev.payload.data(), ev.payload.size(), p);
                    if (mRole == Role::Client && ok) {
                        HandleGpStart(p);
                    }
                    // The whole GP overlay on a client (countdown, times, points)
                    // hangs off mGpActive, which ONLY HandleGpStart sets. Log the
                    // handshake so a "clients see no GP UI" report is one line to
                    // interpret instead of a re-reading of every handler.
                    SPDLOG_INFO("[NetGP] GpStart recv role={} len={} ok={} -> active={} races={}", (int) mRole,
                                ev.payload.size(), ok, mGpActive, (int) mGpTracks.size());
                    break;
                }
                case PacketType::GpOver: {
                    GpOverPayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleGpOver(p);
                    }
                    break;
                }
                case PacketType::GpClose: {
                    GpClosePayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleGpClose(p);
                    }
                    SPDLOG_INFO("[NetGP] GpClose recv role={} -> closing={} remainingMs={}", (int) mRole, mGpClosing,
                                GpCloseRemainingMs());
                    break;
                }
                case PacketType::GpFinish: {
                    GpFinishPayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleGpFinish(p);
                    }
                    SPDLOG_INFO("[NetGP] GpFinish recv role={} char={} timeCs={} -> finishers={}", (int) mRole,
                                p.character, p.timeCs, (int) mGpFinishers.size());
                    break;
                }
                case PacketType::BattleOver: {
                    BattleOverPayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleBattleOver(p);
                    }
                    break;
                }
                case PacketType::BattleTimer: {
                    BattleTimerPayload p{};
                    if (mRole == Role::Client && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleBattleTimer(p);
                    }
                    break;
                }
                case PacketType::BattleGhost: {
                    BattleGhostPayload p{};
                    if (UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleBattleGhost(p, ev.peer);
                    }
                    break;
                }
                case PacketType::Bye: {
                    ByePayload p{};
                    if (mRole == Role::Host && UnpackPayload(ev.payload.data(), ev.payload.size(), p)) {
                        HandleBye(ev.peer, p);
                    }
                    break;
                }
            }
            break;
    }
}

void NetSession::HandleHello(int peer, const HelloPayload& p) {
    WelcomePayload welcome = MakeWelcome();
    welcome.slot = kNoSlot;
    welcome.modsetHash = LocalModsetHash();
    if (p.protocol != kProtocolVersion) {
        SetStatus("Client protocol mismatch");
    } else if (p.modsetHash != 0 && welcome.modsetHash != 0 && p.modsetHash != welcome.modsetHash) {
        SetStatus("Client mod set mismatch");
    } else {
        int8_t slot = FindFreeSlot();
        if (slot >= 0) {
            welcome.slot = (uint8_t) slot;
            mSlots[slot].used = true;
            mSlots[slot].isLocal = false;
            mSlots[slot].peer = peer;
            strncpy(mSlots[slot].name, p.name, kMaxNameLen - 1);
            mSlots[slot].name[kMaxNameLen - 1] = 0;
            // Hand out a character right away so two joiners never spawn as
            // the same racer before either has touched the combo.
            mSlots[slot].character = FirstFreeCharacter((uint8_t) slot);
            // One fewer free row for AI: keep the host's CPU pick feasible.
            const uint8_t freeRows = (uint8_t) (kMaxPlayers - NumOccupiedSlots());
            if (mCpuCount > freeRows) {
                mCpuCount = freeRows;
            }
            SetStatus("Player joined");
        } else {
            SetStatus("Game full, client rejected");
        }
    }
    SendPacket(peer, PacketType::Welcome, welcome);
    SendLobbySnapshot();
    // A client arriving while a GP sits between races (GpIntermission is not the
    // Racing state, so this - not AdmitSpectator - is its entry point) must learn
    // it joined a Grand Prix too. No-op when mGpActive is false.
    if (welcome.slot != kNoSlot) {
        SendGpSnapshot(peer);
        SendBattleTimerSnapshot(peer);
    }
}

void NetSession::HandleWelcome(const WelcomePayload& p) {
    snprintf(mServerVersion, sizeof(mServerVersion), "%s", p.version[0] != '\0' ? p.version : "unknown");
    mReconnectStartedMs = 0;
    mReconnectAttempts = 0;
    if (p.modsetHash != 0 && LocalModsetHash() != 0 && p.modsetHash != LocalModsetHash()) {
        SetDisconnectNotice("Rejected: the host is running a different set of mods");
        SetStatus("Host has different mods");
        Leave();
        return;
    }
    if (p.spectating) {
        // v10: the host is racing and let us in to watch. No slot yet, so we
        // stay out of the Racing state (no scene build, no puppet); the roster
        // snapshots carry the take-over list.
        mSpectating = true;
        SetStatus("Spectating - pick a kart to take over");
        return;
    }
    if (p.slot == kNoSlot) {
        SetDisconnectNotice("The host rejected the join (game full?)");
        SetStatus("Host rejected us (full?)");
        Leave();
        return;
    }
    const bool rejoinedAsSpectator = mSpectating;
    mLocalSlot = p.slot;
    mSpectating = false;
    if (!rejoinedAsSpectator) {
        // A normal rejoin requests the previous character after the host assigns
        // our slot. A takeover already supplied the running kart's character via
        // Handoff, so sending Select here would change it mid-race.
        const int savedCharacter = (int) CVarGetInteger("gMultiplayer.Character", -1);
        if (savedCharacter >= 0 && savedCharacter < (int) kNumCharacters) {
            SetCharacter((uint8_t) savedCharacter);
        }
    }
    SetStatus("Joined lobby");
}

void NetSession::HandleLobby(const LobbyPayload& p) {
    mTrackHash = p.trackId; // clients learn the host's track pick
    if (mRole == Role::Client) {
        mItemRuleCount = p.itemRuleCount;
        memcpy(mItemRules, p.itemRules, sizeof(mItemRules));
        mLobbyGpTracks.clear();
        const uint8_t n = std::min<uint8_t>(p.gpTrackCount, kMaxGpTracks);
        for (uint8_t i = 0; i < n; i++) {
            mLobbyGpTracks.push_back(p.gpTrackHashes[i]);
        }
    }
    mCpuCount = p.cpuCount <= kMaxPlayers ? p.cpuCount : 0;
    // Legacy peer value ignored: the hit feed is always enabled.
    if (p.gameMode <= (uint8_t) GameMode::Battle) {
        // Adopt the host's lobby intention. A mode flip retires a finished
        // battle's board, mirroring the host's SetGameMode reset so a toggle
        // Battle -> Versus -> Battle cannot resurrect a stale result.
        if ((GameMode) p.gameMode != mGameMode) {
            ResetBattleResult();
            mBattleExitToLobby = false;
        }
        mGameMode = (GameMode) p.gameMode;
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        mSlots[i].used = p.slots[i].used != 0;
        mSlots[i].ready = p.slots[i].ready;
        mSlots[i].character = p.slots[i].character;
        mSlots[i].takeable = p.slots[i].takeable; // v10: which karts a spectator may grab
        strncpy(mSlots[i].name, p.slots[i].name, kMaxNameLen - 1);
        mSlots[i].name[kMaxNameLen - 1] = 0;
    }
    FeedSlot view[kMaxPlayers];
    FillRosterView(view);
    NetFeed::Instance().Observe(view);
}

// Roster in the flat shape NetFeed diffs. Names/characters only; the ready and
// takeable flags are UI-local concerns that would only produce noise.
void NetSession::FillRosterView(FeedSlot (&out)[kMaxPlayers]) const {
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        out[i].used = mSlots[i].used;
        out[i].character = mSlots[i].character;
        memcpy(out[i].name, mSlots[i].name, kMaxNameLen);
        out[i].name[kMaxNameLen - 1] = 0;
    }
}

void NetSession::HandleStart(const StartPayload& p) {
    if (mRole == Role::Client) {
        mItemRuleCount = p.itemRuleCount;
        memcpy(mItemRules, p.itemRules, sizeof(mItemRules));
    }
    // A client still holding no slot is a spectator: this race has no row for it,
    // so building a race scene would invent a phantom driver. It keeps watching
    // the take-over list instead. (A mid-race joiner is assigned its slot by
    // HandleTakeover before its Start arrives, so it is not affected.)
    if (mRole == Role::Client && mLocalSlot == kNoSlot) {
        ResetItemAwards();
        return;
    }
    mRaceSeed = p.seed;
    mTrackHash = p.trackId;
    // The map determines the rules for a mixed GP entry; do not let a stale
    // lobby mode or malformed mode byte disagree with the track being loaded.
    mGameMode = GameModeForTrack(mTrackHash);
    if (NetBattleDebugEnabled()) {
        char line[160];
        snprintf(line, sizeof(line), "HandleStart mode=%d track=%08X seed=%08X mask=%02X cpus=%d seq=%u",
                 (int) mGameMode, mTrackHash, mRaceSeed, (unsigned) p.startMask, (int) p.cpuCount,
                 (unsigned) (mStartSeq + 1));
        NetBattleLog(line);
    }
    mCpuCount = p.cpuCount <= kMaxPlayers ? p.cpuCount : 0;
    mRaceCpuCount = mCpuCount;
    mBattleTimerDurationSeconds = p.battleSeconds != 0 ? p.battleSeconds : kBattleDefaultSeconds;
    mBattleTimerSeconds = mBattleTimerDurationSeconds;
    mStartMask = p.startMask; // v9: every machine must spawn the frozen grid
    // v23: adopt the host's CC speed. 0 means "not stamped" -> 150 (vanilla).
    // Clamped to the wire range so a malformed packet cannot hand physics a
    // nonsensical value.
    {
        float cc = p.ccSpeedTenths > 0 ? (float)p.ccSpeedTenths / 10.0f : 150.0f;
        if (cc < 50.0f) { cc = 50.0f; }
        if (cc > 1000.0f) { cc = 1000.0f; }
        mCcSpeed = cc;
    }
    // Legacy v27 hit-feed field ignored: the feed is always enabled.
    // Adopt the host's race index rather than counting locally: this is the one
    // packet that arms every race on every machine, so it is the only place the
    // number can be kept true for clients and for mid-session joiners alike.
    if (mGpActive && p.gpRaceIndex != kNoSlot && p.gpRaceIndex < (uint8_t) mGpTracks.size()) {
        mGpRace = p.gpRaceIndex;
    }
    // v9 mid-race join signature: our own slot was still a free row when the
    // race started, so the Handoff (character + where the kart stands) must
    // land before the scene builds. The packet order Welcome->Start->Handoff
    // makes this rarely observable; gate anyway, the packets can straddle a
    // frame boundary.
    mAwaitHandoff = mRole == Role::Client && mLocalSlot != kNoSlot &&
                    (p.startMask & (uint16_t) (1u << mLocalSlot)) == 0;
    mMidRaceJoin = mAwaitHandoff;
    // Fresh race: drop the previous race's "Finished" board, exactly as the host
    // does in StartRace. The exception is the mid-race joiner, for whom this
    // Start is a REPLAY - its finisher rows just arrived on the GpFinish
    // snapshot and a clear here would wipe the board it is joining mid-race.
    if (!mAwaitHandoff) {
        mGpFinishers.clear();
        ResetItemAwards();
    }
    // v25 net Battle: a fresh Start closes the previous battle's result board
    // (the host does the same in ArmRaceHost). A mid-race joiner's Start is the
    // same arming packet, so clearing here is safe: a joiner never sees the
    // finished battle's board anyway (it only joins a LIVE battle).
    ResetBattleResult();
    mBattleExitToLobby = false;
    mSentRealState = false;
    mSpectating = false; // a spectator that received Start committed via Takeover
    mState = SessionState::Racing;
    mStartSeq++;
    SetStatus("Race started");
}

void NetSession::HandleHandoff(const HandoffPayload& p) {
    if (p.slot == kNoSlot || p.slot >= kMaxPlayers) {
        return;
    }
    mHandoff = p;
    mHasHandoff = true;
    mAwaitHandoff = false;
    SetStatus("Taking over a kart mid-race");
}

void NetSession::SetItemRules(const ItemRule* rules, uint8_t count) {
    if (mRole != Role::Host) {
        return;
    }
    mItemRuleCount = rules == nullptr ? 0 : std::min<uint8_t>(count, kMaxItemRules);
    memset(mItemRules, 0, sizeof(mItemRules));
    for (uint8_t i = 0; i < mItemRuleCount; i++) {
        mItemRules[i] = rules[i];
        SanitizeItemRule(mItemRules[i]);
    }
    SaveItemRulesToConfig();
    SendLobbySnapshot();
}

void NetSession::SetSelectedTrack(uint32_t trackHash) {
    if (mRole != Role::Host) {
        return;
    }
    mTrackHash = trackHash;
    SendLobbySnapshot();
}

// ------------------------------------------------------------ Grand Prix v13
//
// The host owns the map sequence and the scoreboard; clients receive GpStart once,
// one Result per race and a final GpOver. Every machine recomputes the totals from
// those Results with the points table GpStart carried, so the standings on the two
// screens cannot diverge and the host never has to re-send a scoreboard.
//
// Between races nobody visits the engine's single-player lobby (that would mean
// inventing a net lobby scene inside it): both machines stay in a race scene and
// the next track is loaded underneath it by the hot-swap path that mid-race track
// changes already use. Only the GP finale leaves the scene.

void NetSession::SetLobbyGpTracks(const std::vector<uint32_t>& trackHashes) {
    if (mRole != Role::Host || mState != SessionState::Lobby) {
        return;
    }
    const size_t count = std::min(trackHashes.size(), static_cast<size_t>(kMaxGpTracks));
    mLobbyGpTracks.assign(trackHashes.begin(), trackHashes.begin() + count);
    SendLobbySnapshot();
}

void NetSession::StartGrandPrix(const std::vector<uint32_t>& trackHashes) {
    if (mRole != Role::Host || (mState != SessionState::Lobby && !BattleResultHold())) {
        return;
    }
    GpStartPayload gp{};
    gp.numTracks = (uint8_t) (trackHashes.size() > kMaxGpTracks ? kMaxGpTracks : trackHashes.size());
    if (gp.numTracks == 0) {
        return;
    }
    for (uint8_t i = 0; i < gp.numTracks; i++) {
        gp.trackHashes[i] = trackHashes[i];
    }
    memcpy(gp.points, kGpDefaultPoints, sizeof(kGpDefaultPoints));
    gp.cpuCount = mCpuCount;
    gp.closeSeconds = mGpCloseSeconds;
    gp.battleSeconds = mBattleTimerDurationSeconds;
    BeginGp(gp);
    if (!mSoloTest) {
        mTransport.Broadcast(Pack(PacketType::GpStart, gp), -1);
    }
    StartRace(); // arms race 0 on the GP's first track
}

void NetSession::BeginGp(const GpStartPayload& p) {
    if (p.numTracks == 0 || p.numTracks > kMaxGpTracks) {
        SetStatus("Invalid Grand Prix map list");
        return;
    }
    const uint8_t raceIndex = p.raceIndex < p.numTracks ? p.raceIndex : 0;
    if (p.trackHashes[raceIndex] == 0) {
        SetStatus("Invalid Grand Prix map hash");
        return;
    }
    mGpTracks.clear();
    const uint8_t n = p.numTracks > kMaxGpTracks ? kMaxGpTracks : p.numTracks;
    for (uint8_t i = 0; i < n; i++) {
        mGpTracks.push_back(p.trackHashes[i]);
    }
    memcpy(mGpPointsTable, p.points, sizeof(mGpPointsTable));
    mCpuCount = p.cpuCount <= kMaxPlayers ? p.cpuCount : 0;
    mRaceCpuCount = mCpuCount;
    mGpCloseSeconds = p.closeSeconds != 0 ? p.closeSeconds : kGpDefaultCloseSeconds;
    mBattleTimerDurationSeconds = p.battleSeconds != 0 ? p.battleSeconds : kBattleDefaultSeconds;
    mBattleTimerSeconds = mBattleTimerDurationSeconds;
    // A GP begun from the menu carries zeros here; the same packet replayed to a
    // mid-session joiner (SendGpSnapshot) carries the CURRENT race index and the
    // totals banked so far, so the joiner's board starts from the true standing
    // rather than a wiped one. Presence is seeded from "has scored"; karts that
    // have not scored yet get registered when this machine's grid arms.
    mGpRace = raceIndex;
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        mGpPoints[c] = p.pointsByChar[c];
        // The host's own participation set, not "has points": a GP that has not
        // scored yet still has a full field on the board. Derived from points
        // alone, a client that joins mid-race-1 saw only its own kart until the
        // first Result arrived.
        mGpPresent[c] = ((p.presentMask >> c) & 1u) != 0;
    }
    mGpResultMs = 0;
    mGpHasCurrentResult = false;
    mGpExitToLobby = false;
    mGpClosing = false;
    mGpCloseEndMs = 0;
    mGpFinishers.clear();
    mGpRaceOrders.clear(); // fresh summary for the fresh event (also on a joiner's replay)
    mGpRaceFinishTimes.clear();
    mGpRaceResults.clear();
    mGpRaceLapTimes.clear();
    mGpRaceHitCounts.clear();
    mGpRaceBalloons.clear();
    mGpRaceAliveCentiseconds.clear();
    mGpEndStartSeq = 0; // a running GP needs no finale watermark
    mGpActive = true;
    mTrackHash = mGpTracks[mGpRace];
    mGameMode = GameModeForTrack(mTrackHash);
    SetStatus(p.raceIndex == 0 ? "Grand Prix started" : "Joined the Grand Prix");
}

// GP state replay for a client that joins a RUNNING session. GpStart is the only
// packet that sets mGpActive, and every client-side GP handler (GpClose, GpFinish,
// Result) early-returns without it - so a joiner that missed the original
// broadcast shows no countdown, no finish times and no points forever, even
// though racing itself works (the track rides in on Start). The host therefore
// replays the whole GP picture to this one peer: GpStart with the live race index
// and totals, the closing timer if one runs, every finisher logged this race, and
// finally the archived Result. Finishers precede Result so the client archives
// their times when it processes the replayed result.
void NetSession::SendGpSnapshot(int peer) {
    if (mRole != Role::Host || !mGpActive || mSoloTest) {
        return;
    }
    GpStartPayload gp{};
    gp.numTracks = (uint8_t) (mGpTracks.size() > kMaxGpTracks ? kMaxGpTracks : mGpTracks.size());
    for (uint8_t i = 0; i < gp.numTracks; i++) {
        gp.trackHashes[i] = mGpTracks[i];
    }
    memcpy(gp.points, mGpPointsTable, sizeof(gp.points));
    gp.cpuCount = mCpuCount;
    gp.closeSeconds = mGpCloseSeconds;
    gp.battleSeconds = mBattleTimerDurationSeconds;
    gp.raceIndex = mGpRace;
    memcpy(gp.pointsByChar, mGpPoints, sizeof(gp.pointsByChar));
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        if (mGpPresent[c]) {
            gp.presentMask |= (uint8_t) (1u << c);
        }
    }
    SendPacket(peer, PacketType::GpStart, gp);
    if (mGpClosing) {
        GpClosePayload close{};
        const uint64_t now = NowMs();
        const uint64_t rem = mGpCloseEndMs > now ? mGpCloseEndMs - now : 0;
        close.seconds = (uint16_t) ((rem + 999) / 1000); // round up, never zero
        if (close.seconds == 0) {
            close.seconds = 1;
        }
        SendPacket(peer, PacketType::GpClose, close);
    }
    for (const auto& f : mGpFinishers) {
        GpFinishPayload fp{};
        fp.character = f.first;
        fp.timeCs = f.second;
        SendPacket(peer, PacketType::GpFinish, fp);
    }
    if (mState == SessionState::GpIntermission && mGpHasCurrentResult) {
        ResultPayload result = mGpCurrentResult;
        result.alreadyAwarded = 1;
        result.nextRaceSeconds = (uint16_t) ((GpNextRaceRemainingMs() + 999) / 1000);
        SendPacket(peer, PacketType::Result, result);
    }
}

void NetSession::SendBattleTimerSnapshot(int peer) {
    if (mRole != Role::Host || mSoloTest) {
        return;
    }
    if (IsBattleMode() && mBattleTimerActive) {
        const uint64_t now = NowMs();
        const uint64_t remaining = mBattleTimerEndMs > now ? mBattleTimerEndMs - now : 0;
        BattleTimerPayload timer{};
        timer.active = 1;
        timer.seconds = (uint16_t) ((remaining + 999) / 1000);
        SendPacket(peer, PacketType::BattleTimer, timer);
    } else if (IsBattleMode()) {
        // The Start/GP snapshot carries the configured duration. A timer packet
        // with active=0 only prevents a joiner from displaying a stale countdown.
        BattleTimerPayload timer{};
        timer.active = 0;
        timer.seconds = mBattleTimerDurationSeconds;
        SendPacket(peer, PacketType::BattleTimer, timer);
    }
}

void NetSession::HandleGpStart(const GpStartPayload& p) {
    BeginGp(p);
}

// Score one race locally from a finish order. Host and clients run this on
// identical data (the host's own provider / the same Result packet), which is why
// the two scoreboards always agree.
void NetSession::GpAwardCharOrder(const ResultPayload& res, bool awardPoints) {
    mGpResultMs = NowMs();
    uint8_t placeByChar[kNumCharacters];
    GpPlaceByChar(res.charOrder, placeByChar);
    if (awardPoints) {
        GpAwardPoints(placeByChar, mGpPointsTable, mGpPoints);
    }
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        if (placeByChar[c] != kNoSlot) {
            mGpPresent[c] = true;
        }
    }
    // Archive this race for the finale's map-by-map summary (both machines, one
    // call each per race, same payload -> identical archives). Indexed by race
    // number so a stray duplicate could never mis-order the summary; a gap
    // (shouldn't happen) simply never fills.
    const size_t slot = mGpRace < kMaxGpTracks ? mGpRace : 0;
    if (mGpRaceOrders.size() <= slot) {
        mGpRaceOrders.resize(slot + 1);
        mGpRaceFinishTimes.resize(slot + 1);
        mGpRaceResults.resize(slot + 1);
        mGpRaceLapTimes.resize(slot + 1);
        mGpRaceHitCounts.resize(slot + 1);
        mGpRaceBalloons.resize(slot + 1);
        mGpRaceAliveCentiseconds.resize(slot + 1);
    }
    mGpRaceResults[slot] = res;
    mGpRaceResults[slot].alreadyAwarded = 1;
    mGpCurrentResult = mGpRaceResults[slot];
    mGpHasCurrentResult = true;
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        for (uint8_t lap = 0; lap < 3; lap++) {
            mGpRaceLapTimes[slot][c][lap] = res.lapTimeCs[c][lap];
        }
        mGpRaceHitCounts[slot][c] = res.hitsByChar[c];
        mGpRaceBalloons[slot][c] = res.balloonsByChar[c];
        mGpRaceAliveCentiseconds[slot][c] = res.aliveCentisecondsByChar[c];
    }
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        mGpRaceOrders[slot][c] = placeByChar[c];
        mGpRaceFinishTimes[slot][c] = 0;
    }
    for (const auto& f : mGpFinishers) {
        if (f.first < kNumCharacters) {
            mGpRaceFinishTimes[slot][f.first] = f.second;
        }
    }
}

void NetSession::HostFinishGpRace() {
    if (mRole != Role::Host || !mGpActive || mState != SessionState::Racing) {
        return;
    }
    ResultPayload res{};
    res.gpRaceIndex = mGpRace;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        res.charOrder[i] = kNoSlot;
    }
    if (mResultProvider) {
        mResultProvider(res); // authoritative finish order, per character
    }
    res.nextRaceSeconds = mGpResultSeconds;
    GpAwardCharOrder(res);
    mState = SessionState::GpIntermission;
    mGpClosing = false;
    mGpNextRaceMs = NowMs() + (uint64_t) mGpResultSeconds * 1000;
    if (!mSoloTest) {
        mTransport.Broadcast(Pack(PacketType::Result, res), -1);
    }
    SetStatus("Race done");
}

// Owner's rule: the FIRST kart across the line starts a closing countdown for
// everyone still on track; when it expires each racer keeps the place it was in
// at that moment. Only the host's clock decides; clients mirror it for display.
void NetSession::HostBeginGpClose() {
    if (mRole != Role::Host || !mGpActive || mState != SessionState::Racing || mGpClosing) {
        return;
    }
    mGpClosing = true;
    mGpCloseEndMs = NowMs() + (uint64_t) mGpCloseSeconds * 1000;
    if (!mSoloTest) {
        GpClosePayload close{};
        close.seconds = mGpCloseSeconds;
        mTransport.Broadcast(Pack(PacketType::GpClose, close), -1);
    }
    SetStatus("Finish line open - closing timer running");
}

void NetSession::HandleGpClose(const GpClosePayload& p) {
    // No Racing-state gate: a replayed GpClose from SendGpSnapshot arrives while
    // this machine is still a spectator with no scene yet. The countdown only
    // draws once a race scene is live, and a scene that loads a second late just
    // starts a second lower - cheaper than a second deadline channel.
    if (!mGpActive || mGpClosing) {
        return;
    }
    mGpClosing = true;
    mGpCloseEndMs = NowMs() + (uint64_t) (p.seconds ? p.seconds : mGpCloseSeconds) * 1000;
    SetStatus("First kart finished - finish-line timer running");
}

uint32_t NetSession::GpCloseRemainingMs() const {
    const uint64_t now = NowMs();
    return mGpCloseEndMs > now ? (uint32_t) (mGpCloseEndMs - now) : 0;
}

uint32_t NetSession::GpNextRaceRemainingMs() const {
    const uint64_t deadline = mRole == Role::Host
                                  ? mGpNextRaceMs
                                  : mGpResultMs + (uint64_t) mGpCurrentResult.nextRaceSeconds * 1000;
    const uint64_t now = NowMs();
    return deadline > now ? (uint32_t) (deadline - now) : 0;
}

// A kart crossed the line. Its place is simply its position in the log, which is
// why no rank maths is involved anywhere here: the first across IS the winner, and
// the closing timer only decides the places of the karts still out there.
void NetSession::HostRecordGpFinish(uint8_t character, uint32_t timeCs) {
    if (mRole != Role::Host || !mGpActive || character >= kNumCharacters) {
        return;
    }
    for (const auto& f : mGpFinishers) {
        if (f.first == character) {
            return; // a kart is recorded once, no matter how often the flag stays up
        }
    }
    mGpFinishers.emplace_back(character, timeCs);
    if (!mSoloTest) {
        GpFinishPayload p{};
        p.character = character;
        p.timeCs = timeCs;
        mTransport.Broadcast(Pack(PacketType::GpFinish, p), -1);
    }
}

void NetSession::HandleGpFinish(const GpFinishPayload& p) {
    if (!mGpActive || p.character >= kNumCharacters) {
        return;
    }
    for (const auto& f : mGpFinishers) {
        if (f.first == p.character) {
            return;
        }
    }
    mGpFinishers.emplace_back(p.character, p.timeCs);
}

void NetSession::HandleResult(const ResultPayload& p) {
    if (!mGpActive || p.gpRaceIndex != mGpRace) {
        return; // duplicate/late Result after we already moved on
    }
    if (p.alreadyAwarded) {
        if (mGpHasCurrentResult) {
            return; // duplicate replay; the current archived result is already present
        }
        // A replay carries an already-awarded result and must not award points again.
        GpAwardCharOrder(p, false);
        mState = SessionState::GpIntermission;
        mGpClosing = false;
        SetStatus("Race done");
        return;
    }
    if (mState == SessionState::GpIntermission || mState != SessionState::Racing) {
        return; // duplicate Result or a result received at the wrong race phase
    }
    GpAwardCharOrder(p);
    mState = SessionState::GpIntermission;
    mGpClosing = false;
    SetStatus("Race done");
}

void NetSession::AdvanceGpRace() {
    if (mRole != Role::Host || !mGpActive) {
        return;
    }
    if (mGpRace + 1 >= mGpTracks.size()) {
        GpOverPayload over{};
        memcpy(over.pointsByChar, mGpPoints, sizeof(over.pointsByChar));
        mGpActive = false;
        mGpExitToLobby = true; // race_logic.c seam takes us out of the scene
        mGpEndStartSeq = mStartSeq; // the finale's shelf-life starts here
        SetStatus("Grand Prix over");
        if (!mSoloTest) {
            mTransport.Broadcast(Pack(PacketType::GpOver, over), -1);
        }
        return;
    }
    mGpRace++;
    mGpHasCurrentResult = false;
    mGpFinishers.clear(); // fresh board for the next race
    mTrackHash = mGpTracks[mGpRace];
    mGameMode = GameModeForTrack(mTrackHash);
    mBattleTimerActive = false;
    mBattleTimerEndMs = 0;
    mBattleTimerSeconds = mBattleTimerDurationSeconds;
    // Spectators skip HandleStart (they have no slot, so no scene to build), which
    // means the Start carrying the new race index does not reach their bookkeeping.
    // Hand each one a fresh GP snapshot so their points board stays truthful for as
    // long as they watch before taking a kart.
    for (const auto& spectator : mSpectatorNames) {
        SendGpSnapshot(spectator.first);
        SendBattleTimerSnapshot(spectator.first);
    }
    StartRace();
}

void NetSession::HandleGpOver(const GpOverPayload& p) {
    memcpy(mGpPoints, p.pointsByChar, sizeof(mGpPoints));
    mGpActive = false;
    mGpClosing = false;
    mGpExitToLobby = true;
    mGpEndStartSeq = mStartSeq; // the finale's shelf-life starts here
    SetStatus("Grand Prix over");
}

bool NetSession::GpCharPresent(uint8_t character) const {
    return character < kNumCharacters && mGpPresent[character];
}

uint8_t NetSession::GpStandings(uint8_t outOrder[kNumCharacters]) const {
    return GpStandingsOrder(mGpPoints, mGpPresent, outOrder);
}

bool NetSession::ConsumeGpExitToLobby() {
    if (!mGpExitToLobby) {
        return false;
    }
    mGpExitToLobby = false;
    mState = SessionState::Lobby;
    return true;
}

void NetSession::ReturnToLobby() {
    if (mRole == Role::Offline || mState == SessionState::Lobby || mState == SessionState::Offline) {
        return;
    }
    mState = SessionState::Lobby;
    mGpExitToLobby = false;
    mBattleExitToLobby = false;
    mAwaitHandoff = false;
    // Roster truth resumes immediately: the heartbeat (250 ms) would otherwise
    // leave a freshly unstuck session looking empty for a quarter second.
    if (mRole == Role::Host) {
        SendLobbySnapshot();
    }
}

void NetSession::SetCpuCount(uint8_t n) {
    if (mRole != Role::Host) {
        return;
    }
    const uint8_t freeRows = (uint8_t) (kMaxPlayers - NumOccupiedSlots());
    mCpuCount = n <= freeRows ? n : freeRows;
}

void NetSession::SetCcSpeed(float cc) {
    if (mRole != Role::Host) {
        return; // host-authoritative: only the host sets the CC speed
    }
    if (cc < 50.0f) {
        cc = 50.0f;
    }
    if (cc > 1000.0f) {
        cc = 1000.0f;
    }
    mCcSpeed = cc;
}

// v10: a spectator commits to the kart on that row. Host-authoritative: we just
// ask and wait for the Welcome(slot) + Start + Handoff that turns us into a
// driver; the local takeable flag is cleared optimistically so the button does
// not stay live while the round trip is in flight.
void NetSession::RequestTakeover(uint8_t slot) {
    if (mRole != Role::Client || !mSpectating || slot >= kMaxPlayers) {
        return;
    }
    TakeoverPayload p{ slot };
    SendPacket(mHostPeer, PacketType::Takeover, p);
    mSlots[slot].takeable = 0;
    SetStatus("Taking that kart...");
}

// v11: the host owns the ranking (its field is the only one that has always
// simulated every kart; a guest's local sort keys on finish-line history it
// lacks for karts that only exist there as puppets). Every State packet that
// leaves the host - its own kart, its filler karts, and a relayed guest packet -
// carries the host's currentRank for that lobby slot.
void NetSession::ApplyRankStamp(StatePayload& p) {
    p.rank = kNoRank;
    if (mRankProvider && p.slot < kMaxPlayers) {
        p.rank = ClampRank(mRankProvider(p.slot));
        mStampedRank[p.slot] = p.rank;
    }
}

void NetSession::HandleState(const StatePayload& p) {
    if (p.slot >= kMaxPlayers) {
        return;
    }
    // A client records the host's stamp from every packet it sees - including
    // the echo of its own kart (the host broadcasts relays to all peers), which
    // is how a client learns ITS OWN rank. The host records through
    // ApplyRankStamp instead, from its own field.
    if (mRole != Role::Host) {
        mStampedRank[p.slot] = ClampRank(p.rank);
    }
    if (p.slot == mLocalSlot) {
        // During a mid-race join, accept the host's stand-in until our first
        // real snapshot has been sent; afterwards, never puppet our own kart.
        if (!mMidRaceJoin || mSentRealState) {
            return;
        }
        RemoteState& rs = mRemote[p.slot];
        rs.snap = p;
        rs.lastUpdateMs = NowMs();
        rs.valid = true;
        return;
    }
    StatePayload stored = p;
    RemoteState& rs = mRemote[p.slot];
    rs.snap = stored;
    rs.lastUpdateMs = NowMs();
    rs.valid = true;
    if (mRole == Role::Host) {
        // relay to every other guest, overwriting the sender's rank claim with
        // the host's authoritative one (a guest cannot rank the field anyway)
        ApplyRankStamp(stored);
        auto bytes = Pack(PacketType::State, stored);
        mTransport.Broadcast(bytes, -1);
    }
}

void NetSession::HandleEventPacket(const EventPayload& p, int peer) {
    if (p.type == (uint8_t) ItemEvent::Award) {
        // Award notifications update bookkeeping only; never queue actor events.
        if (p.slot >= kMaxPlayers || p.itemId >= 16 ||
            (peer >= 0 && SlotOfPeer(peer) != (int8_t) p.slot)) {
            return;
        }
        RecordItemAward(p.itemId, p.slot);
        if (mRole == Role::Host) {
            mTransport.Broadcast(Pack(PacketType::Event, p), -1);
        }
        return;
    }
    if (mRole == Role::Host) {
        if (p.type == (uint8_t) ItemEvent::Consume) {
            // Bugfix 2026-12-19: Consume names the item's OWNER slot, which can
            // be an unclaimed CPU-filler kart (mSlots[slot].used == false), so
            // the used-bit test below would drop exactly those reports and the
            // filler's real shell/banana would linger. Range-check and relay.
            if (p.slot >= kMaxPlayers || p.targetSlot >= kMaxPlayers) {
                return; // malformed, drop
            }
            auto bytes = Pack(PacketType::Event, p);
            mTransport.Broadcast(bytes, -1);
            mItemEvents.push_back({ p }); // host observes its own game too
            return;
        }
        if (p.type == (uint8_t) ItemEvent::BattleHit) {
            // v26 Battle hit feed: attacker/victim can be a CPU filler kart
            // occupying an unclaimed grid slot (mSlots[slot].used == false), so
            // the used-bit test below would drop exactly those hits. Range-check
            // both slot bytes and relay unchanged; the victim's owner machine is
            // the only emitter by construction.
            if (p.slot >= kMaxPlayers || p.targetSlot >= kMaxPlayers) {
                return; // malformed pair, drop (self-hits p.slot == p.targetSlot ARE valid)
            }
            if (mGameMode != GameMode::Battle) {
                return; // hit feed is Battle-only (v26); stale packets ignored
            }
            auto bytes = Pack(PacketType::Event, p);
            mTransport.Broadcast(bytes, -1);
            mItemEvents.push_back({ p }); // host observes its own game too
            return;
        }
        // host-side validation: only slots that actually exist may act
        if (p.slot >= kMaxPlayers || !mSlots[p.slot].used) {
            return; // unknown slot, drop
        }
        auto bytes = Pack(PacketType::Event, p);
        mTransport.Broadcast(bytes, -1);
        mItemEvents.push_back({ p }); // host observes its own game too
    } else {
        mItemEvents.push_back({ p });
    }
}

void NetSession::HandleSelect(int peer, const SelectPayload& p) {
    int8_t slot = SlotOfPeer(peer);
    if (slot == -1) {
        return;
    }
    // first-come lock: don't overwrite if another slot already holds it
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (i != (uint8_t) slot && mSlots[i].used && mSlots[i].character == p.character) {
            return;
        }
    }
    mSlots[slot].character = p.character;
    SendLobbySnapshot();
}

// Lobby rename: a guest asked to change its name. Write it into the sender's own
// slot (the host is the only authority on the roster) and rebroadcast, so every
// machine sees the new name without a rejoin. Empty names are ignored.
void NetSession::HandleRename(int peer, const RenamePayload& p) {
    int8_t slot = SlotOfPeer(peer);
    if (slot == -1 || p.name[0] == 0) {
        return;
    }
    strncpy(mSlots[slot].name, p.name, kMaxNameLen - 1);
    mSlots[slot].name[kMaxNameLen - 1] = 0;
    SendLobbySnapshot();
}

// Rename this machine's slot in the live lobby. Host: update slot 0 (the host is
// always slot 0) and rebroadcast. Client: send a Rename packet; the host writes it
// into the sender's slot and rebroadcasts. No-op when offline.
void NetSession::SetPlayerName(const char* name) {
    if (name == nullptr || name[0] == 0) {
        return;
    }
    // Config persistence belongs to the UI caller that owns gMultiplayer.Name, not
    // this network layer. Both callers already write the CVar before calling here;
    // doing it twice wrote the whole config file twice per keystroke.
    if (mRole == Role::Host) {
        mPlayerName = name;
        strncpy(mSlots[0].name, name, kMaxNameLen - 1);
        mSlots[0].name[kMaxNameLen - 1] = 0;
        SendLobbySnapshot();
    } else if (mRole == Role::Client) {
        RenamePayload p{};
        strncpy(p.name, name, kMaxNameLen - 1);
        p.name[kMaxNameLen - 1] = 0;
        SendPacket(mHostPeer, PacketType::Rename, p);
    }
}

// P4a: a client said Bye - it pressed Leave on purpose. Release the slot the
// same way the PeerDisconnected path does (the used->unused flip is what arms
// the puppet layer's AI hand-back), with the client's reason in the log so a
// voluntary exit is distinguishable from a dropped link. The socket teardown
// that follows will queue one more PeerDisconnected for this peer, which is
// harmless: SlotOfPeer no longer matches it once the slot is cleared.
void NetSession::HandleBye(int peer, const ByePayload& p) {
    const int8_t slot = SlotOfPeer(peer);
    // WARN so it survives the Release log filter (see SendBye): this line and the
    // client's SendBye line are the two ends of the same packet, and a report of
    // "Leave did nothing" is only diagnosable with both present or one absent.
    SPDLOG_WARN("[Net] Peer {} said Bye: {}", peer, p.reason);
    if (slot == -1) {
        return; // already gone, or never had a slot (spectator)
    }
    ReleaseOccupiedSlot((uint8_t) slot);
    SetStatus("A player left");
    mSpectatorNames.erase(peer); // a spectator that left before picking
}

void NetSession::ReleaseOccupiedSlot(uint8_t slot) {
    if (mRole != Role::Host || slot >= kMaxPlayers || !mSlots[slot].used) {
        return;
    }
    mSlots[slot].used = false;
    mSlots[slot].peer = -1;
    memset(&mRemote[slot], 0, sizeof(mRemote[slot]));
    // A departed human must become an AI filler on the next track, including
    // when the host originally started an eight-human race with zero fillers.
    mCpuCount = (uint8_t) std::min<uint8_t>(kMaxPlayers - NumOccupiedSlots(), mCpuCount + 1);
    LUSLOG_DEBUG("[NetSession] ReleaseOccupiedSlot slot={} cpuCount={}", (int) slot, (int) mCpuCount);
    SendLobbySnapshot();
}

void NetSession::SendLobbySnapshot() {
    if (mRole != Role::Host) {
        return;
    }
    LobbyPayload p{};
    p.numSlots = kMaxPlayers;
    p.gameMode = (uint8_t) mGameMode; // host's lobby intention (Versus/GP vs Battle)
    p.itemRuleCount = mItemRuleCount;
    memcpy(p.itemRules, mItemRules, sizeof(p.itemRules));
    p.trackId = mTrackHash;
    p.cpuCount = mCpuCount;
    p.gpTrackCount = (uint8_t) std::min(mLobbyGpTracks.size(), static_cast<size_t>(kMaxGpTracks));
    for (uint8_t i = 0; i < p.gpTrackCount; i++) {
        p.gpTrackHashes[i] = mLobbyGpTracks[i];
    }
    // v27: the Battle hit log is the HOST's setting - publish it so guests
    // Legacy field retained for protocol compatibility.
    p.battleHitLog = 1;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        p.slots[i].slot = i;
        p.slots[i].used = mSlots[i].used ? 1 : 0;
        p.slots[i].ready = mSlots[i].ready;
        p.slots[i].character = mSlots[i].character;
        // v10: which free rows hold a kart the host could hand to a spectator.
        p.slots[i].takeable = (TakeableFlags() & (1u << i)) != 0 ? 1 : 0;
        // A free row's ROSTER character is meaningless during a race - it is
        // either the last driver's stale pick or the untouched default (0 =
        // Mario). A spectator's take-over button names the kart, so publish the
        // character of the AI kart actually standing on that row (the probe is
        // the same source the host validates the request against). Without this
        // every vacant row reads "Mario", and the duplicate labels also trip
        // ImGui's duplicate-ID assert in the take-over list.
        if (mState == SessionState::Racing && p.slots[i].takeable && mTakeableProbe != nullptr) {
            uint8_t kartChar = 0;
            if (mTakeableProbe(i, kartChar)) {
                p.slots[i].character = kartChar;
            }
        }
        strncpy(p.slots[i].name, mSlots[i].name, kMaxNameLen - 1);
    }
    auto bytes = Pack(PacketType::Lobby, p);
    mTransport.Broadcast(bytes, -1);
    // The host never receives its own broadcasts, so it diffs the roster it
    // just published: guests' joins (and its own rename/pick) appear on its
    // banner stack the same way they do for everyone else.
    FeedSlot view[kMaxPlayers];
    FillRosterView(view);
    NetFeed::Instance().Observe(view);
}

int8_t NetSession::FindFreeSlot() const {
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (!mSlots[i].used) {
            return (int8_t) i;
        }
    }
    return -1;
}

int8_t NetSession::SlotOfPeer(int peer) const {
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (mSlots[i].used && mSlots[i].peer == peer) {
            return (int8_t) i;
        }
    }
    return -1;
}

uint8_t NetSession::CountPlayers() const {
    uint8_t n = 0;
    for (const auto& s : mSlots) {
        if (s.used) {
            n++;
        }
    }
    return n;
}

void NetSession::SetDisconnectNotice(const char* msg) {
    strncpy(mDisconnectNotice, msg, sizeof(mDisconnectNotice) - 1);
    mDisconnectNotice[sizeof(mDisconnectNotice) - 1] = 0;
    mDisconnectNoticeMs = NowMs();
}

// P4a: the voluntary-exit notification. Client -> host only; the host never
// needs to say bye to itself. Queued through the transport, so it flushes on
// the IO thread before Leave()'s Disconnect() closes the socket.
void NetSession::SendBye(const char* reason) {
    if (mRole != Role::Client) {
        return;
    }
    ByePayload p{};
    strncpy(p.reason, reason, kMaxNameLen - 1);
    p.reason[kMaxNameLen - 1] = 0;
    // WARN so it survives the Release log filter: without a line on BOTH ends a
    // "the host never saw my Leave" report cannot be told apart from "the client
    // never sent it" (or "the client was an older exe" - see the version line in
    // Engine.cpp, also WARN for the same reason).
    SPDLOG_WARN("[Net] SendBye to host peer {} reason='{}'", mHostPeer, p.reason);
    SendPacket(mHostPeer, PacketType::Bye, p);
}

void NetSession::SetStatus(const char* msg) {
    strncpy(mStatus, msg, sizeof(mStatus) - 1);
    mStatus[sizeof(mStatus) - 1] = 0;
    SPDLOG_INFO("[Net] {}", mStatus);
}

} // namespace SK::Net
