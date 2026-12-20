#ifndef RACE_LOGIC_H
#define RACE_LOGIC_H

/* Function Prototypes */

void func_802903D8(Player*, Player*);
void func_8028DF00(void);
void func_8028DF38(void);
void func_8028E028(void);
void update_player_battle_status(void);
void func_8028E298(void);
void set_next_course(void);
void func_8028E438(void);
void func_8028E678(void);
void func_8028EC38(s32);
void func_8028EC98(void);
void start_race(void);
f32 func_8028EE8C(s32);
void func_8028EEF0(s32);
void func_8028EF28(void);
void func_8028F3E8(void);
void update_race_position_data(void);
void func_8028F474(void);
void func_8028F4E8(void);
void func_8028F588(void);
void func_8028F8BC(void);
void func_8028F914(void);
void func_8028F970(void);
void func_8028FBD4(void);
void func_8028FC34(void);
void func_8028FCBC(void);
void func_80290314(void);
void func_80290338(void);
void func_80290360(void);
void func_80290388(void);
void func_802903B0(void);
void func_802909F0(void);
void func_80290B14(void);

// v26 Battle hit feed cause ids for the C side (mirror NetProtocol.h
// kBattleHitStar / kBattleHitGhostBomb / kBattleHitBump). Item causes are the
// plain ITEM_* ids.
#define NET_BATTLE_HIT_STAR 10
#define NET_BATTLE_HIT_GHOST_BOMB 12
#define NET_BATTLE_HIT_BUMP 13

#ifdef __cplusplus
extern "C" {
#endif
struct Actor;
// Non-zero while this machine is a network guest: the host owns pause, so the
// guest must not react to START (implemented in NetPuppet.cpp).
int NetIsGuestClient(void);
// Non-zero while hosting or joined; suppresses the title attract demo (see
// menu_items.c func at the gMenuTimingCounter arming site).
int NetplaySessionActive(void);
// Role bridge for the C pause menu (implemented in NetPuppet.cpp): NetIsHostRole
// is 1 when this machine is the host; NetGetHostName copies the host's lobby name
// (slot 0) into out. Used so the host's pause banner says "only continue is
// allowed" while a guest's says "[host] is pausing, please stand by".
int NetIsHostRole(void);
void NetGetHostName(char* out, int outLen);
// Contact diagnostic (implemented in NetPuppet.cpp, no-op unless the puppet-debug cvar
// is on): records one line per resolved kart-vs-kart contact, rate limited per pair.
void NetLogKartContact(int idOne, int idTwo, float dist, float contactDist, float penetration, float relSpeed,
                       int oneLocal, int twoLocal);
// Sound diagnostic (implemented in NetPuppet.cpp, gated in external.c by the
// gNetAudioDebug cvar): one SPDLOG_WARN "[AudioDbg] ..." line attributed to a
// kart (HOST/CLIENT/CPU/PUPPET) - engine start, doppler, range/vol/freq/pan,
// skid state changes and one-shot sounds.
void NetAudioLog(const char* line);
// Overwrite the engine's per-player rank arrays with the authoritative order
// (host: own progress sort; guest: the host's stamps) - implemented in
// NetPuppet.cpp, called from func_80290B14 right before func_80059C50 copies
// those arrays into the HUD badge's shadow, so the corrected order is what the
// frame's consumers actually read. No-op offline.
void NetSyncRanks(void);
// True once when this machine's netplay Grand Prix has finished and its race
// scene should hand back to the menu instead of the single-player results screen
// (implemented in NetPuppet.cpp; consumes the session's one-shot flag).
int NetGpShouldExitToLobby(void);
void NetFillPodiumCeremony(void);
int NetCeremonyHolding(void);
int NetCeremonyLoopPinned(void);
// Non-zero when the local machine simulates this player (its own human, or an
// AI kart while hosting) and therefore owns its item events (NetPuppet.cpp).
int NetLocalDrivesPlayer(s32 playerId);
// Non-zero while playerId is a network puppet (position streamed from another
// machine): local item entities must not damage it, because the hit resolves
// organically on the machine that owns the kart (NetPuppet.cpp).
int NetIsPuppetPlayer(s32 playerId);
// Movement this machine actually achieved for a remote puppet, in the engine's
// displacement-per-frame units. Returns 1 and fills out[3] when playerId is a
// puppet whose motion we drive; 0 means "read that kart's own player->velocity"
// (a kart this machine simulates). Exists because a puppet's pl->velocity is
// deliberately left zero - writing it would feed vanilla's ungated movement
// integrator (NetPuppet.cpp, UpdatePuppets).
int NetKartVelocity(s32 playerId, f32 out[3]);
// Broadcast a thunderbolt strike so peers hit their own karts (NetPuppet.cpp).
void NetBroadcastThunder(s32 playerId);
// Called from destroy_destructable_actor (actors.c) right before an item actor
// dies to damage. When its owner is a remote puppet, the actor is this
// machine's replica and the hit has to be reported so the owner consumes its
// real copy; the victim's damage is resolved locally here (NetPuppet.cpp).
void NetReportItemHit(struct Actor* actor);
// func_8007B040 Boo hook: pick a random remote victim from the mirrored item
// windows (humans first, CPU filler fallback), broadcast BooSteal, and return
// 1 with *outItem = the game ITEM_* id. 0 => no candidate, empty grant
// (NetPuppet.cpp).
int NetBooStealTarget(s32 playerId, s32* outItem);
// Client-server Phase 1 (host drives guest physics): write each owned guest slot's
// freshest input onto its gControllers pad, called from read_controllers() after the
// physical pads refresh. Self-gated - a no-op unless gNetClientServer is on and this
// machine is the host (NetPuppet.cpp).
void NetApplyRemotePads(void);
// Client-server: note the button/stick EDGES on our own pad for the ~30 Hz Input
// packet. Must run right after the pads refresh and before the sim consumes them
// (item use clears buttonPressed when it fires). No-op offline (NetPuppet.cpp).
void NetRecordLocalEdges(void);
// Non-zero when playerId is a GUEST kart the host simulates (PLAYER_HUMAN only for
// its input path, no human at this machine). Vanilla "local human" machinery -
// race finish, hot-seat pause - must treat these karts as non-human. (NetPuppet.cpp)
int NetHostGuestKart(s32 playerId);
// Non-zero for playerId 0 on a client-server CLIENT, whose own kart is a puppet of
// the host and therefore lacks PLAYER_HUMAN. The race-finish cascade is exactly the
// machinery that ENDS the race on that machine, so it must run for this kart as if
// it were human (the inverse of NetHostGuestKart). (NetPuppet.cpp)
int NetCsClientOwnKart(s32 playerId);
// Netplay battle diagnostic (implemented in NetPuppet.cpp): zero-cost guard so
// callers only format/snprintf a line when the gNetBattleDebug cvar is on.
int NetBattleDebugEnabled(void);
void NetBattleLog(const char* line);
// v25/v28 net Battle: a ghost bomb detonated (func_8008FC1C). Only the kart's
// OWNER machine broadcasts; peers start the same short explosion transition as
// the owner on ConsumeBattleGhost (NetPuppet.cpp).
void NetBattleGhostReset(s32 playerId);
// Netplay-only: advance the bomb -> explosion/smoke -> roaming-ghost transition.
// Returns nonzero while that transition is still in its explosion phase, so
// bomb-vs-kart damage cannot be applied during the visual transition.
int NetBattleGhostTransitionActive(s32 playerId);
// v26 net Battle hit feed: a landed hit between two karts. The victim's owner
// machine emits; attackerPid/victimPid are playerIds, cause is a NetItem id or
// kBattleHitStar/kBattleHitGhostBomb/kBattleHitBump. Battle netplay only; no
// gameplay change, just the banner + per-kart hit counters (NetPuppet.cpp).
void NetReportBattleHit(s32 attackerPid, s32 victimPid, s32 cause);
// v27 Battle bump: the contact partner of a kart, recorded by the kart-vs-kart
// collision  so a hard-speed spinout (func_8002B9CC) can announce it. Defined
// in race_logic.c.
extern s32 gBattleBumpPartnerPid[];
// v25/v31 net Battle exit seam: true once when a Battle result is in
// (HostFinishBattle / BattleOver received). Implemented in NetPuppet.cpp.
int NetBattleShouldExitToLobby(void);
int NetBattleResultHold(void);
#ifdef __cplusplus
}
#endif

extern f32 gLapCompletionPercentByPlayerId[];
extern s32 gGPCurrentRaceRankByPlayerId[]; // D_801643B8 (position for each player)
extern u16 bCourseGhostDisabled;

#endif
