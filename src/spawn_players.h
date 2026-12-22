#ifndef SPAWN_PLAYERS_H
#define SPAWN_PLAYERS_H

#include "camera.h"
#include <common_structs.h>

#ifdef __cplusplus
extern "C" {
#endif
// Monotonic counter incremented after every netplay grid spawn. The overlay uses
// it to avoid caching the previous race's karts under a newly armed StartSeq.
uint32_t NetplayGridSpawnSeq(void);
// Spawn row for grid index i during a net race (= the lobby slot driving it);
// -1 offline. Defined with C linkage in engine/network/NetPuppet.cpp.
int NetplayRowForGridIndex(int gridIndex);
// 1 when grid index i is an unclaimed tile the host's CPU-opponent count does
// not cover: leave that kart inactive instead of spawning it. Every machine
// derives the same answer from the shared roster + Start payload.
int NetplaySkipGridIndex(int gridIndex);
// v23 CC speed (host-authoritative): returns the CC value to use for this race.
// During a net race it returns the session's CcSpeed() on every machine; offline
// or outside a net race it falls back to the local gEnableCustomCC/gCustomCC pair,
// or -1.0f if custom CC is disabled (meaning "use the vanilla tables"). Defined
// with C linkage in engine/network/NetPuppet.cpp.
float NetCcSpeedOverride(void);
// CC-honest display factor for the HUD speedometer: 1.0 at vanilla 150cc,
// ~1.94 at 1000cc (the ratio of the CC-scaled top speed to the 150cc top speed).
// Multiply the digital readout's raw number by this so it tracks the current class.
// Defined with C linkage in engine/network/NetPuppet.cpp.
float NetCcSpeedDisplayFactor(void);
#ifdef __cplusplus
}
#endif

/* Function Prototypes */
/** @cond */
void spawn_player(Player*, s8, f32, f32, f32, f32, u16, s32);
void func_80039AE4(void);
void func_80039DA4(void);
void spawn_and_set_player_spawns(void);
void spawn_players_gp_one_player(f32*, f32*, f32);
void spawn_players_versus_one_player(f32*, f32*, f32);
void spawn_players_netplay_one_player(f32*, f32*, f32);
// v25 net Battle: place the 8-grid-row field on the arena's opposite pairs
// (row order frozen per arena; see spawn_players.c). Called from
// spawn_and_set_player_spawns when gModeSelection == BATTLE and a net session
// is live, since the stock arena dispatcher has no SCREEN_MODE_1P case.
void spawn_players_netplay_battle(void);
void spawn_players_gp_two_player(f32* arg0, f32* arg1, f32);
void spawn_players_versus_two_player(f32*, f32*, f32);
void spawn_players_2p_battle(f32*, f32*, f32);
void func_8003B318(f32*, f32*, f32);
void spawn_players_3p_battle(f32*, f32*, f32);
void func_8003B870(f32*, f32*, f32);
void spawn_players_4p_battle(f32*, f32*, f32);
void func_8003BE30(void);
void func_8003C0F0(void);
void func_8003CD78(void);
void func_8003CD98(Player*, Camera*, s8, s8);
void spawn_players_and_cameras(void);
void spawn_single_player_camera(u32 mode);
void spawn_multiplayer_cameras(u32 mode);
void load_kart_textures(void);
void func_8003DB5C(void);

extern f32 D_80165210[];
extern f32 D_80165230[];
extern s16 D_80165270[];
extern f32 gPlayerCurrentSpeed[];
extern f32 gPlayerWaterLevel[];
extern s32 D_801652C0[];
extern s32 D_801652E0[];
extern s16 D_80165300[];
extern u16 gCopyPathIndexByPlayerId[];
extern s16 gCopyNearestWaypointByPlayerId[];
extern s16 D_80165330[];
extern s16 D_80165340;
extern Player* D_801653C0[];
extern bool gPlayerIsThrottleActive[];
extern s32 gPlayerAButtonComboActiveThisFrame[];
extern s32 gFrameSinceLastACombo[];
extern s32 gCountASwitch[];
extern bool gIsPlayerTripleAButtonCombo[];
extern s32 gTimerBoostTripleACombo[];
extern bool gPlayerIsBrakeActive[];
extern s32 gPlayerBButtonComboActiveThisFrame[];
extern s32 gFrameSinceLastBCombo[];
extern s32 gCountBChangement[];
extern bool gIsPlayerTripleBButtonCombo[];
extern s32 gTimerBoostTripleBCombo[];
extern s16 chooseCPUPlayers[];
extern s16 D_8016556E;
extern s16 D_80165570;
extern s16 D_80165572;
extern s16 D_80165574;
extern s16 D_80165576;
extern s16 D_80165578;
extern s16 D_8016557A;
extern s16 D_8016557C;
extern s16 D_8016557E;
extern s16 D_80165580;
extern s16 D_80165582;
/** @endcond */

#endif
