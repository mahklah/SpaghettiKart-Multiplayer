#pragma once

#include <vector>

// Bridges SK::Net::NetSession into the engine's Player array.
//
// The engine spawns the grid itself (1 human + CPUs) when the RACING menu
// transition runs, so this layer does no spawning:
//   - local player  -> always playerId 0 (the camera slot), regardless of
//                      its net slot number; its state feeds the snapshot provider
//   - remote slot   -> takes over a CPU kart: clears PLAYER_CPU so the AI and
//                      player physics stop driving it (an PLAYER_EXISTS-only
//                      slot is inert), then we lerp pos/rot toward snapshots
//   - session end   -> puppet karts are marked inactive

#include <cstdint>

#include "NetSession.h"

class AText;
struct Actor; // engine item actor (racing/actors.h); pointer-only use here

namespace SK::Net {

class NetPuppet {
public:
    static NetPuppet& Instance();

    void Tick(); // call every frame after thread5_iteration()

private:
    NetPuppet() = default;

    void OnRaceStart(NetSession& net);
    void UpdatePuppets(NetSession& net);
    void DrainBattleGhost(NetSession& net); // v25 Ghost reset events
    void SyncPause(NetSession& net); // host mirrors its own pause state, guests follow
    // Temporary diagnostic for the v11/v12 rank pipeline: logs this machine's
    // engine ranks next to the host's stamped ranks every 2 s. mStampMask marks
    // (bit per slot) rows whose stamp had not landed when SyncRanks ran.
    void RankDiag(NetSession& net);
    uint32_t mStampMask = 0;
    // Grand Prix (v13): the host's finish order for a race that just ended, one
    // characterId per place (kNoSlot-padded). Built from the same authoritative
    // progress order the HUD ranks come from, so the scoreboard and the badge can
    // never disagree. Also drives the one-shot race-finish report and the finale
    // exit back to the session lobby.
    void ProvideRaceResult(ResultPayload& out);
    void TickGrandPrix(NetSession& net);
    // v25 net Battle: host-only match-end authority. Tracks the participant
    // set + elimination order from gPlayerBalloonCount and, once the engine
    // sets RACE_FINISHED (update_player_battle_status on the host), sends one
    // BattleOver with the winner slot and elimination order. Latched per race.
    void TickBattle(NetSession& net);
    // Netplay-only bomb -> mutual tumble/launch -> explosion/smoke -> roaming-
    // ghost transition. The first 18 frames are the hit reaction; the next 18
    // are the explosion/smoke phase. Zero means no transition is pending.
    uint8_t mBattleGhostTransition[kMaxPlayers] = {};
    bool mBattlePartsKnown = false;
    bool mBattleDone = false;
    bool mBattlePart[kMaxPlayers] = {};
    bool mBattleElimDone[kMaxPlayers] = {};
    uint8_t mBattleElimOrder[kMaxPlayers] = {};
    uint8_t mBattleElimCount = 0;
    uint32_t mStartSeqSeen = 0; // Start counter value the current race was entered on
    uint32_t mFinishSeen = 0;   // bit per playerId already logged as finished
    uint32_t mLapCompletionCs[kMaxPlayers][3] = {};
    int32_t mLastLapCount[kMaxPlayers] = {};
    // True only once THIS machine's race has actually gone green. The session's
    // Start counter bumps while the previous race's scene is still loaded (the GP
    // hot-swap arms the next race before the new track exists), so without this
    // latch the previous race's already-finished karts would trigger the closing
    // timer the instant the next track's race was armed.
    bool mRaceArmed = false;
    // Watchdog clock for the session-state fix: steady ms since THIS machine's
    // engine left the race scene (0 = inside a scene, or nothing to time). A
    // finished race whose scene exited without the GP seam would otherwise
    // leave the session parked in Racing forever. See NetPuppet::Tick.
    uint64_t mMenuSinceMs = 0;
    // Set once this machine has actually stood in the race scene (gGamestate
    // == RACING) for the current race, so the watchdog never mistakes the
    // track load between Start and the green light for a scene that went away.
    bool mSceneEntered = false;
    // Host-lost reaction: the disconnect notice stamp we already acted on. The
    // host leaving mid-race or mid-menu must put this client back on the main
    // menu with the multiplayer page open, exactly once per notice. See Tick.
    uint64_t mHostLostHandledNoticeMs = 0;
    // Session state the watchdog is currently armed for; any change re-arms it
    // (a new race, or a restored lobby, both start a fresh observation).
    int mWatchdogState = -1;
    // Start counter of the race the watchdog is armed for; a bump re-arms it so
    // the GP hot-swap's track load is never mistaken for a lost scene.
    uint32_t mWatchdogStartSeq = 0;
    // THE ranking authority (v12), driven by NetSyncRanks() in race_logic.c
    // right before the HUD copies the rank arrays - see the comment there. The
    // host computes race rank from actual progress (gCourseCompletionPercentBy-
    // PlayerId = laps + lap fraction) - NOT the engine's sort, which keys on
    // finish-line touch TIMESTAMPS and ranks a fallen-behind kart FIRST. The
    // host overwrites its own engine rank arrays with that order and stamps the
    // same numbers into every State packet; clients copy the stamps verbatim.
    // Rank belongs to the KART (and thus to the character on it), whoever or
    // whatever drives it: an away kart's position goes stale, it gets overtaken,
    // it sinks to LAST.
public:
    void SyncRanks(NetSession& net);
    // Seed the engine's gCharacterIdByGPOverallRank (the single-player GP's
    // rank-to-character table that setup_podium_ceremony builds the podium off)
    // from this session's final standings, and arm the ceremony-exit timer.
    // Called from race_logic.c on the frame the finale's quit transition starts;
    // both machines hold the same standings so they build the same ceremony.
    void FillPodiumCeremony(NetSession& net);
private:
    // How long the net Grand Prix's podium ceremony is held before this layer
    // hands the screen back to the start menu (the still-connected lobby). This
    // hold is the ceremony's ONLY exit - unskippable by owner request, and the
    // ceremony loop pins its own gate shut while we hold (code_80281C40.c).
    // Counted in CEREMONY FRAMES, not wall-clock seconds: the ceremony's whole
    // animation (gCutsceneShotTimer, the fireworks actorTimer, and the CheepCheep
    // jump -> trophy-drop object states) advances exactly once per rendered frame,
    // so a real-time timer on this uncapped port raced ahead of the animation and
    // cut it off mid-sequence - the earlier 15 s / 30 s / 45 s values each landed
    // somewhere different and none finished the trophy drop. 2050 frames is the
    // full top-three cutscene (shots 0-7 sum to 1735) plus ~315 frames of the
    // endless winner-hold shot, enough to see the fish launch, the trophy arc onto
    // the podium and the sparkles begin. Frame-locked, so it plays out identically
    // at any framerate (34 s at 60 fps, 17 s at 120 fps).
    static constexpr uint32_t kCeremonyHoldFrames = 2050;
    bool mCeremonyActive = false;    // a net ceremony is armed or on screen
    uint32_t mCeremonyFrames = 0;    // ceremony frames elapsed (the hold clock)
    bool mCeremonySeen = false;      // the ceremony gamestate has actually been reached
    bool mCeremonyExiting = false;   // gate opened; waiting out its black frames
    // Host: rank 0..7 per playerId by progress desc (kNoRank for karts that do
    // not exist on this machine).
    static void ComputeProgressRanks(uint8_t (&outRanks)[kMaxPlayers]);
    void SyncItems(NetSession& net);         // emit equip/release/hit events for held items
    void ApplyRemoteItems(NetSession& net);  // spawn/convert/consume replicas for peer events
    void Diag();                     // temporary: log why human control is gated
    void Reset();
public:
    // True while the net Grand Prix's podium ceremony is armed or on screen.
    // The overlay's standings board waits behind it, so the run ends podium
    // first and score second rather than printing the table over the ceremony.
    bool CeremonyPending() const { return mCeremonyActive; }
    // True while the net layer still OWNS the ceremony's ending: the ceremony
    // loop pins its own exit gate shut for exactly as long as this holds, and
    // stands down the instant mCeremonyExiting opens the release window (our
    // own 4-frame exit must not be pinned shut by the same guard).
    bool CeremonyPinned() const { return mCeremonyActive && !mCeremonyExiting; }

public:
    // An item actor just died to damage (called from destroy_destructable_actor,
    // before its state flips). If its owner is a puppet, the actor is this
    // machine's replica and the hit must be reported so the owner consumes the
    // real item; the victim's own damage is resolved locally here.
    void ReportItemHit(struct Actor* actor);

    // Boo: pick a random remote slot whose mirrored window holds an item,
    // claim it and broadcast BooSteal. -1 when no remote candidate: the C
    // hook then leaves the grant empty (vanilla's nobody-has-an-item case).
    // Plain int, not s32: this header sits ahead of the game typedefs.
    int BooStealGrant(int playerId, int* outItem);

    // ---- read-only views for the race overlay (NetOverlayWindow) ----
    // Bit i set => playerId i is a puppet on THIS machine (see sPuppetMask).
    uint32_t PuppetMask() const;
    // Displacement-per-frame achieved for playerId's puppet, or nullptr when this
    // machine does not drive it. Consumed by kart-vs-kart contact (race_logic.c);
    // see the write site in UpdatePuppets for why it is not pl->velocity.
    // float, not f32: this header sits ahead of the game typedefs.
    const float* VelocityOf(int playerId) const {
        if (playerId < 0 || playerId >= kMaxPlayers) {
            return nullptr;
        }
        return mVelocityByPid[playerId];
    }
    // Slot -> playerId bijection used everywhere in this layer (exposed so the
    // overlay maps roster rows onto gPlayers without duplicating it).
    static int8_t SlotToPlayerId(uint8_t slot, uint8_t localSlot);
    bool BattleGhostTransitionActive(uint8_t slot) const {
        return slot < kMaxPlayers && mBattleGhostTransition[slot] != 0;
    }
    // Start or complete the netplay-only bomb -> explosion/smoke -> ghost
    // transition. These are also used by the C effects/detonation seam.
    void BeginBattleGhostTransition(uint8_t slot);
    bool CompleteBattleGhostTransition(uint8_t slot);

private:
    void SpawnHeldReplica(uint8_t itemId, int8_t pid); // Equip event -> orbiting replica
    bool ReleaseHeldReplica(const EventPayload& ev, int8_t pid); // Use: flip the replica in place
    void ConsumeHeldItem(const EventPayload& ev, int8_t pid);    // Hit: kill this machine's real item
    void ConsumeFreeItem(const EventPayload& ev); // Consume: kill our copy of a free item

    // BooSteal on the victim's machine: reset its real item window the way
    // vanilla's steal path does, and destroy any held actor of that type
    // (rare race: the victim pressed the button between pick and theft).
    void ClearLocalItem(int pid, uint8_t itemId);
    // P4: a puppeted kart whose driver left mid-race becomes an engine AI
    // filler again, so the field stays a full grid (and the driver can rejoin
    // into the same kart). False = kart not present this frame; retry.
    bool HandLostKartToAI(int8_t pid, uint8_t slot);
    // Drop this machine's replica actors of itemId owned by pid (no Stow
    // report: the theft itself is the authoritative removal message).
    void ClearReplicaActors(int pid, uint8_t itemId);

    // Mid-race join (v9): take the taken-over CPU kart's live spot, heading
    // and speed while this machine's own pre-race sequence still holds our
    // kart, then hand control to the player without waiting for the lights.
    void ApplyPendingHandoff(NetSession& net);

    HandoffPayload mHandoff{};        // briefing, kept fresh by the host's stand-in
    bool mPendingHandoff = false;     // takeover armed, not yet released
    bool mHandoffPlaced = false;      // took the spot at least once this scene
    bool mHandoffWasGated = false;    // kart gated last frame (rising-edge detect)
    bool mHandoffSawPreRace = false;  // this scene ran its pre-green phase
    bool mHandoffReleased = false;    // local green light passed: player drives

    // Which wire item each slot's item window holds, mirrored from the
    // Equip/Use/Stow/BooSteal event stream; the Boo steal pool. Only
    // actor-backed items ever appear (mushroom/star/thunder have no Equip).
    // flags2 tracks the boo invisibility edge per slot.
    uint8_t mSlotKnownItem[kMaxPlayers] = {};
    uint8_t mPrevFlags2[kMaxPlayers] = {};

    // playerId currently puppeteering for each net slot (-1 = none)
    int8_t mPlayerOfSlot[kMaxPlayers];
    // P4 driver-left hand-back: armed on a puppeted slot's used->unused flip,
    // counts frames down to the HandLostKartToAI call (0 = off).
    uint16_t mAdoptCountdown[kMaxPlayers] = {};
    bool mSlotWasUsed[kMaxPlayers] = {}; // occupancy seen last frame
    int32_t mTargetPos[kMaxPlayers][3]; // latest snapshot, 16.16
    uint16_t mTargetRot[kMaxPlayers];   // yaw, binary angle
    int32_t mTargetSpeed[kMaxPlayers];  // 16.16
    // v18: owner's slide/lean angle (player->unk_0C0), mirrored so remote karts
    // lean, show their side on a turn, and appear to slide. Smoothed per frame
    // like yaw, because it arrives at the snapshot rate.
    int16_t mTargetLean[kMaxPlayers];
    int16_t mTargetSteer[kMaxPlayers]; // v19: player->unk_078, the camera's drift cue
    // Movement actually achieved per frame, keyed by PLAYERID (not slot) because
    // that is how the collision code identifies a kart. Read back through
    // NetKartVelocity; see the write site in UpdatePuppets for why this is not
    // just pl->velocity.
    float mVelocityByPid[kMaxPlayers][3] = {};
    // v20: owner's drift tier (0 white / 1 yellow / 2+ orange) and drift timer.
    uint8_t mTargetDriftState[kMaxPlayers];
    uint8_t mTargetDriftTimer[kMaxPlayers];
    // v24: owner's player->unk_098, the engine-sound input; copied straight
    // onto the puppet (see SnapshotKart for why the consumer reads it).
    uint16_t mTargetEngine[kMaxPlayers] = {};
    bool mHasTarget[kMaxPlayers];
    // The interpolation segment's OLD end: the pose that was newest when the
    // CURRENT snapshot arrived. The draw traverses prev -> newest across one
    // observed interval, so the cost is a constant one-interval lag and never a
    // prediction. Prev is only meaningful when mHasPrevTarget is set.
    int32_t mPrevTargetPos[kMaxPlayers][3]; // 16.16
    bool mHasPrevTarget[kMaxPlayers] = {};
    // The raw arrival, in engine units - the reference the probe measures from.
    // Deliberately not the drawn position: a probe that compares the draw to the
    // draw reads 0.0 forever and hides real lag (and a rate derived from it makes
    // the kart race ahead then snap back - the B2b sawtooth).
    float mRawPacketPos[kMaxPlayers][3] = {};
    // B3b: the packet cadence in RELATIVE MILLISECONDS, measured on this machine.
    // The sender paces its snapshots on its own frame base (16 or 33 ms) and the
    // receiver renders on its own, so the gap between two arrivals can only be
    // expressed in real time - in frames it alternates 2, 1, 2, 1 on a 60 fps
    // renderer and the interpolation expires one frame late (the "host rubber
    // banding" the owner still saw with the frame-counted span).
    int32_t mIntervalMs[kMaxPlayers] = {};
    uint64_t mArrivalMs[kMaxPlayers] = {};
    uint8_t mPrevFlags[kMaxPlayers] = {}; // effect bits from the last snapshot (squish edge detect)
    bool mRacing = false;
    bool mHostPaused = false; // last pause state the host broadcast
    // Netplay fixed race pacing: while a race is live, every machine is pinned at
    // exactly 60 logic ticks per wall-clock second - 60 fps x 1 tick normally, with
    // a durable 30 fps x 2 tick fallback if the host cannot reach 60 fps. Local
    // fps/tick settings are saved and restored when the race ends; because the
    // logic rate is fps x gTickLogic, any per-machine difference desyncs the race.
    bool mRacePacingOn = false;
    int mSavedInterpFps = 30;
    int mSavedTickLogic = 2;
    bool mPaceFallback30 = false; // set once the 60 fps target proved unreachable
    // Measured rendered frame rate while pacing (logic steps/s are fps x gTickLogic).
    uint64_t mPaceSinceMs = 0;
    uint32_t mPaceFrames = 0;
    int mPaceLowWindows = 0;
    uint64_t mPaceAppliedMs = 0; // when the current pacing window opened, for the log
    void DisableRacePacing(const char* why);
    AText* mNameTag[kMaxPlayers] = {};

    // Last observed actor state per actor-list slot (-1 = not tracked).
    // Resized to the actor list every frame; detects the held->free transition
    // of item actors owned by karts this machine drives.
    std::vector<int16_t> mItemPrevState;
};

} // namespace SK::Net
