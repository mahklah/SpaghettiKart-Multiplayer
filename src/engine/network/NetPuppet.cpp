#include "NetPuppet.h"

#include <chrono>
#include <cmath>
#include <cstring>

#include <spdlog/spdlog.h>

#include "NetProtocol.h"
#include "engine/network/NetFeed.h" // v26 Battle hit feed: banner stack reuse
#include "engine/TrackBrowser.h"
#include "engine/World.h"
#include "engine/actors/Text.h"
#include "port/Game.h"
#include "port/Engine.h" // GameEngine::NetplayFpsOverride (race frame pacing)

#include <ship/Context.h>

extern "C" {
#include "defines.h"
#include "main.h"
#include "menus.h"            // gCharacterSelections
#include "update_objects.h"   // init_smoke_particle for the detonation transition
#include "render_objects.h"   // func_80056A40 for the visible bomb transition
#include "code_800029B0.h" // gIsGamePaused, gIsInQuitToMenuTransition
#include "code_80057C60.h" // D_8018D168 (green-light gate for human control attach)
#include "menu_items.h"     // func_8009E5BC (thunder flash SFX), gCharacterIdByGPOverallRank
#include "ending/code_80281C40.h" // gGotoMenu: the podium ceremony's own exit gate
#include "replays.h"        // gPauseTriggered
#include "racing/race_logic.h" // func_8028DF00/DF38
#include "racing/math_util.h"   // calculate_orientation_matrix (puppet held items orbit with it)
#include "effects.h"            // func_8008C528 / trigger_high_tumble (puppet shell damage)
#include "audio/external.h" // func_800C9F90 (pause/resume music)
#include "racing/actors.h"  // item actor structs, add_actor_to_empty_slot, ACTOR_*/state enums
#include "racing/actors_extended.h" // drop_banana_in_banana_bunch (Hit consumption)
#include "racing/collision.h"       // COLLISION / NO_COLLISION return codes
extern s16 gPlayerBalloonCount[]; // battle lives; non-negative off the battle path too
// Rank mirror (code_80005FD0.c). Declared here instead of via code_80005FD0.h
// to keep that header's weight out of this translation unit. race_logic.h
// (included below) carries gGPCurrentRaceRankByPlayerId; these are its twins
// plus the progress variables the authoritative rank is computed from.
extern s32 gGPCurrentRaceRankByPlayerIdDup[];
extern s32 gLapCountByPlayerId[]; // engine's own laps-crossed counter, all karts
extern f32 gPreviousPlayerZ[];    // last frame's Z, the datum the crossing test uses
extern f32 gCourseCompletionPercentByPlayerId[]; // laps + lap fraction (-1000 = gone)
// Path-follow bookkeeping (code_80005FD0.c). A mid-race joiner seeds these for
// its own kart from the Handoff so rank/minimap continuity starts from the
// taken-over kart's position instead of the start line.
extern u16 gNearestPathPointByPlayerId[];
extern u16 gPathIndexByPlayerId[];
// Item-window grant (update_objects.c): re-seats the handoff's held item in
// the joiner's own window once the countdown releases its kart.
void func_8007ABFC(s32 playerId, s32 itemId);
// Shell despawn bookkeeping (code_80005FD0.c). Declared here instead of via
// code_80005FD0.h to keep that header's weight out of this translation unit.
s32 add_green_shell_in_unexpired_actor_list(s32);
s32 add_red_shell_in_unexpired_actor_list(s32);
s32 add_blue_shell_in_unexpired_actor_list(s32);
// Item-window flag helpers (update_objects.c) + the window object layout, for
// the Boo steal's window reset. Local declarations keep update_objects.h out.
void func_800722A4(s32 objectIndex, s32 flag); // set object flag
void func_800722CC(s32 objectIndex, s32 flag); // clear object flag
bool func_80072320(s32 objectIndex, s32 flag); // test object flag
}
#include "objects.h" // Object, ItemWindowObjects, gObjectList, gItemWindowObjectByPlayerId
// Declared directly rather than including spawn_players.h / render_player.h:
// spawn_players.h wraps NetplayRowForGridIndex/NetplaySkipGridIndex in
// extern "C", which contradicts the C++ definitions further down this file
// (C2732). Only the symbols the probe needs are pulled in. check_player_camera_
// collision is NOT one of them on purpose - it short-circuits to true (no culling
// on PC), so the probe replicates its geometry instead of calling it.
extern "C" {
extern s16 D_80165578; // draw-gate radii, set per screen mode by func_80039AE4
extern s16 D_8016557A;
}
// NB: the gPlayersToRenderCount/gPlayersToRenderPlayerId load list was probed
// here briefly and removed. That list only exists INSIDE the render pass - it is
// reset to 0 at render_player.c:349 and :389 - so reading it from the logic
// thread always yields 0 and looked like "the renderer dropped every kart".
// player->unk_002's draw bit (sampled as `draw` below) is the authoritative
// signal: try_rendering_player renders a kart if and only if it is set.

// race_logic.c / menu_items.c consult this so a guest can neither pause nor
// unpause on its own; the host's flag is the only source of truth.
extern "C" int NetIsGuestClient(void) {
    return SK::Net::NetSession::Instance().GetRole() == SK::Net::Role::Client ? 1 : 0;
}

// True while hosting or joined. menu_items.c uses this to keep the title
// screen's attract-demo timer from arming gDemoMode while the multiplayer
// lobby window (which never touches gMenuTimingCounter) sits idle: the demo
// hijacks the net race with countdownless AI karts and quits on any button.
extern "C" int NetplaySessionActive(void) {
    return SK::Net::NetSession::Instance().GetRole() != SK::Net::Role::Offline ? 1 : 0;
}

// Role bridge for the C pause menu (menu_items.c): the host sees "only continue
// is allowed", a guest sees "[host] is pausing, please stand by". The host is
// always slot 0, whose name rides in the lobby slot table.
extern "C" int NetIsHostRole(void) {
    return SK::Net::NetSession::Instance().GetRole() == SK::Net::Role::Host ? 1 : 0;
}
extern "C" void NetGetHostName(char* out, int outLen) {
    if (out == nullptr || outLen <= 0) {
        return;
    }
    out[0] = 0;
    const SK::Net::NetSlot& host = SK::Net::NetSession::Instance().Slot(0);
    strncpy(out, host.name, (size_t) outLen - 1);
    out[outLen - 1] = 0;
}

// v23 CC speed resolver (host-authoritative). Called from spawn_players.c and
// code_80005FD0.c when building the grid and the CPU target-speed tables.
// Returns the CC value to use for this race:
//   - during a net race: the session's CcSpeed() on every machine (host's number)
//   - otherwise: the local gEnableCustomCC/gCustomCC pair, exactly as before
//   - if custom CC is disabled and offline: -1.0f meaning "vanilla tables"
extern "C" float NetCcSpeedOverride(void) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() != SK::Net::Role::Offline && net.RaceSceneLive()) {
        return net.CcSpeed(); // host's number, adopted by every machine
    }
    // Offline (or a net session that has not armed a race): honour the local
    // single-player custom CC exactly as before, so existing behaviour is
    // byte-identical.
    if (CVarGetInteger("gEnableCustomCC", 0) == 1) {
        return CVarGetFloat("gCustomCC", 150.0f);
    }
    return -1.0f; // vanilla
}

// CC-honest speed for the HUD speedometer. The digital readout prints
// player->speed * 12 (see render_digital_speedometer), which at vanilla 150cc
// full throttle reads ~100 - the dial's designed full scale. The CC feature scales
// the kart's actual top speed by the same lerp the grid uses (CC_50=290 .. CC_150=320
// extrapolated), so at 1000cc the true top speed is ~2x the 150cc value and the raw
// number would blow past the dial. This returns the multiplicative factor to apply so
// the readout tracks the current class: 1.0 at 150cc (byte-identical to before),
// ~1.94 at 1000cc. NetCcSpeedOverride() == -1 means "vanilla tables", factor 1.0.
// Declared in spawn_players.h; defined here with C linkage like the resolvers above.
extern "C" float NetCcSpeedDisplayFactor(void) {
    const float cc = NetCcSpeedOverride();
    if (cc < 0.0f) {
        return 1.0f; // vanilla: no scaling, readout unchanged
    }
    // Same linear extrapolation the grid lerp uses: anchored on CC_50 (290) and
    // CC_150 (320) top speeds, so the factor is the ratio of the scaled top speed to
    // the 150cc top speed. Clamped to a sane range so a malformed CC cannot produce a
    // nonsensical readout.
    const float top50 = 290.0f;
    const float top150 = 320.0f;
    const float scaled = top50 + (cc - 50.0f) * (top150 - top50) / 100.0f;
    float factor = scaled / top150;
    if (factor < 0.0f) {
        factor = 0.0f;
    }
    if (factor > 8.0f) {
        factor = 8.0f;
    }
    return factor;
}

// Per-frame rank sync, called from race_logic.c's func_80290B14 immediately
// before func_80059C50 copies gGPCurrentRaceRankByPlayerId into the HUD badge's
// shadow array (D_8018CF98). It MUST run at that seam: the engine recomputes
// its (wrongly sorted, or on a client plainly fictional) ranks earlier in the
// same frame, and a correction applied after the copy - e.g. from NetPuppet::
// Tick at the end of push_frame - never reaches the badge until next frame,
// i.e. never at all. Offline: the engine owns the ranks, hands off entirely.
extern "C" void NetSyncRanks(void) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline) {
        return;
    }
    SK::Net::NetPuppet::Instance().SyncRanks(net);
}

// v25/v28 net Battle: a ghost bomb detonated (func_8008FC1C). Only the kart's
// OWNER machine speaks for it; peers start the same explosion transition on the
// relayed BattleGhost event (DrainBattleGhost).
extern "C" int NetBattleGhostTransitionActive(s32 playerId) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline || playerId < 0 || playerId >= NUM_PLAYERS) {
        return 0;
    }
    const uint8_t localSlot = net.LocalSlot();
    const uint8_t slot = (uint8_t) (playerId == 0 ? localSlot
                                                  : (playerId <= (int) localSlot ? playerId - 1 : playerId));
    return SK::Net::NetPuppet::Instance().BattleGhostTransitionActive(slot) ? 1 : 0;
}

extern "C" void NetBattleGhostReset(s32 playerId) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline || net.GetState() != SK::Net::SessionState::Racing) {
        return;
    }
    if (playerId < 0 || playerId >= NUM_PLAYERS || !NetLocalDrivesPlayer(playerId)) {
        return; // not ours to announce
    }
    // Inlined from SlotForPlayerId (that helper is defined below this point).
    const uint8_t localSlot = net.LocalSlot();
    const uint8_t slot = (uint8_t) (playerId == 0 ? localSlot : (playerId <= (int) localSlot ? playerId - 1 : playerId));
    SK::Net::NetPuppet::Instance().BeginBattleGhostTransition(slot);
    net.BroadcastBattleGhost(slot);
    if (NetBattleDebugEnabled()) {
        char line[128];
        snprintf(line, sizeof(line), "ghost reset pid=%d slot=%d role=%d", (int) playerId, (int) slot,
                 (int) net.GetRole());
        NetBattleLog(line);
    }
}

// Grid index -> starting-grid row, called from spawn_players.c while the race
// scene builds. The row is the lobby slot that drives this grid position, so
// every machine spawns every kart on the same tile (see OnRaceStart for the
// inverse mapping). -1 offline: spawn_players falls back to identity.
extern "C" int NetplayRowForGridIndex(int gridIndex) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline || gridIndex < 0 ||
        gridIndex >= (int) SK::Net::kMaxPlayers) {
        return -1;
    }
    const uint8_t localSlot = net.LocalSlot();
    return gridIndex == 0 ? localSlot : (gridIndex <= localSlot ? gridIndex - 1 : gridIndex);
}

// 1 when this grid index sits on an unclaimed lobby row beyond the host's CPU
// count, so spawn_players_netplay_one_player leaves the kart inactive. Filler
// CPUs fill free rows from the pole backwards on every machine. Occupancy here
// is the race-START mask (v9), never the live roster: a player who joined
// mid-race must not make a late-loading machine erase his kart's grid row or
// shift the spare answers behind it. The local human's own row is never
// skipped - for a mid-race joiner it is exactly the free row being taken over.
extern "C" int NetplaySkipGridIndex(int gridIndex) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline || gridIndex < 0 ||
        gridIndex >= (int) SK::Net::kMaxPlayers) {
        return 0;
    }
    const int row = NetplayRowForGridIndex(gridIndex);
    if (row < 0 || row == (int) net.LocalSlot()) {
        return 0;
    }
    // Solo test never receives a Start packet: fall back to the live roster
    // there, exactly like the character walk in OnRaceStart.
    const uint8_t mask = net.StartMask() ? net.StartMask() : [&net]() {
        uint8_t m = 0;
        for (uint8_t s = 0; s < SK::Net::kMaxPlayers; s++) {
            if (net.Slot(s).used) {
                m |= (uint8_t) (1u << s);
            }
        }
        return m;
    }();
    if (mask & (uint8_t) (1u << row)) {
        return 0;
    }
    uint8_t freeBefore = 0;
    for (uint8_t s = 0; s < (uint8_t) row; s++) {
        if (!(mask & (uint8_t) (1u << s))) {
            freeBefore++;
        }
    }
    return freeBefore < net.RaceCpuCount() ? 0 : 1;
}

// Bitmask of playerIds currently puppeteered from remote snapshots. Puppets
// are neither PLAYER_HUMAN nor PLAYER_CPU, so engine gates keyed on those
// (drift smoke in code_80057C60.c) need to ask us instead. Set on puppet
// takeover, cleared on race start/reset.
static uint32_t sPuppetMask = 0;
// P4: puppet ticks between "the session says this driver is gone" and the
// hand-back to the engine AI (room for the disconnect's last packets to settle).
constexpr uint16_t kAdoptDelayFrames = 8;
extern "C" int NetIsPuppetPlayer(s32 playerId) {
    return playerId >= 0 && playerId < 32 ? (int) ((sPuppetMask >> playerId) & 1u) : 0;
}

// Non-zero while this machine simulates playerId itself (its own human kart,
// or an AI filler kart while hosting) and therefore owns the item events that
// kart produces. Puppets answer with 0: their owner machine emits for them.
extern "C" int NetLocalDrivesPlayer(s32 playerId) {
    if (SK::Net::NetSession::Instance().GetRole() == SK::Net::Role::Offline) {
        return 1;
    }
    return playerId >= 0 && playerId < 32 && !((sPuppetMask >> playerId) & 1u) ? 1 : 0;
}

// Value the engine's D_80164498 FOV addend should hold right now (degrees, 0 =
// leave the view alone) so a remote kart passing close stays in the picture.
//
// Measured need, not a guess. A kart's horizontal half-angle off the camera
// heading is atan(|lateral| / forward); the engine's fieldOfView is VERTICAL, so
// the vertical FOV that contains it is 2*atan(tan(half)/aspect) - see the
// NetProtocol.h helpers and their self-check. Probe run 4: the puppet is off-frame
// 42% of the time, and the median off-frame kart sits 53 deg off the heading
// (host) / 30 deg (joiner) while fov=40 at 4:3 only covers +/-26 deg.
//
// Called by use_thunder_item (actors_extended.c): tell the other machines to
// strike their own karts. No actor and no position involved. Offline races
// no-op inside BroadcastItemEvent (session not Racing).
extern "C" void NetBroadcastThunder(s32 playerId) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline || !NetLocalDrivesPlayer(playerId)) {
        return;
    }
    const uint8_t localSlot = net.LocalSlot();
    SK::Net::EventPayload ev{};
    ev.type = (uint8_t) SK::Net::ItemEvent::Use;
    ev.slot = (uint8_t) (playerId == 0 ? localSlot : (playerId <= localSlot ? playerId - 1 : playerId));
    ev.itemId = (uint8_t) SK::Net::NetItem::Thunderbolt;
    ev.targetSlot = SK::Net::kNoSlot;
    net.BroadcastItemEvent(ev);
}

// destroy_destructable_actor hook: forwards to the puppet layer, which decides
// whether the dying actor is a replica of a puppet's item (see NetPuppet.h).
extern "C" void NetReportItemHit(struct Actor* actor) {
    SK::Net::NetPuppet::Instance().ReportItemHit(actor);
}

// v26 Battle hit feed helpers. cause byte -> wording ("a red shell") and slot ->
// display name (roster name for a human slot, "CPU <character>" for an AI
// filler slot riding an unclaimed grid row).
static const char* BattleHitCauseWord(uint8_t cause) {
    switch (cause) {
        case (uint8_t) SK::Net::NetItem::Banana:
            return "a banana";
        case (uint8_t) SK::Net::NetItem::BananaBunch:
            return "a banana bunch";
        case (uint8_t) SK::Net::NetItem::GreenShell:
            return "a green shell";
        case (uint8_t) SK::Net::NetItem::TripleGreenShell:
            return "a triple green shell";
        case (uint8_t) SK::Net::NetItem::RedShell:
            return "a red shell";
        case (uint8_t) SK::Net::NetItem::TripleRedShell:
            return "a triple red shell";
        case (uint8_t) SK::Net::NetItem::BlueSpinyShell:
            return "a blue spiny shell";
        case (uint8_t) SK::Net::NetItem::FakeItemBox:
            return "a fake item box";
        case SK::Net::kBattleHitStar:
            return "a star";
        case SK::Net::kBattleHitGhostBomb:
            return "a ghost bomb";
        case SK::Net::kBattleHitBump:
            return "a bump";
        default:
            return "an item";
    }
}

static std::string BattleSlotDisplayName(SK::Net::NetSession& net, uint8_t slot) {
    if (slot >= SK::Net::kMaxPlayers) {
        return "?";
    }
    const SK::Net::NetSlot& s = net.Slot(slot);
    if (s.used) {
        return s.name[0] != 0 ? s.name : "Player";
    }
    // Unclaimed slot: an AI filler kart. Its character id lives on the playerId
    // the slot maps to (same rule CollectRows uses).
    const int pid = SK::Net::NetPuppet::SlotToPlayerId(slot, net.LocalSlot());
    if (pid >= 0 && pid < NUM_PLAYERS) {
        const int ch = gPlayers[pid].characterId;
        if (ch >= 0 && ch < (int) SK::Net::kNumCharacters) {
            return std::string("CPU ") + SK::Net::kCharacterNames[ch];
        }
    }
    return "CPU";
}

// One landed hit: bump the session's hit counters (per-kart + match total) and
// push the banner line. Shared by the emitter's local report and the peers' relayed apply.
static void ApplyBattleHit(SK::Net::NetSession& net, uint8_t attackerSlot, uint8_t victimSlot, uint8_t cause) {
    if (attackerSlot >= SK::Net::kMaxPlayers || victimSlot >= SK::Net::kMaxPlayers) {
        return;
    }
    if (net.IsBattleMode()) {
        net.AddBattleHit(attackerSlot);
    }
    {
        // Bug 25: in Battle, the hit that removes the last balloon is a kill.
        const int8_t victimPid = SK::Net::NetPuppet::SlotToPlayerId(victimSlot, net.LocalSlot());
        const bool killingBlow = net.IsBattleMode() && victimPid >= 0 && victimPid < NUM_PLAYERS &&
                                 gPlayerBalloonCount[victimPid] <= 0;
        const char* action = killingBlow ? "killed" : "hit";
        const std::string attackerName = BattleSlotDisplayName(net, attackerSlot);
        const std::string text = attackerSlot == victimSlot
                                     ? attackerName + " " + action + " themselves with " + BattleHitCauseWord(cause)
                                     : attackerName + " " + action + " " + BattleSlotDisplayName(net, victimSlot) +
                                           " with " + BattleHitCauseWord(cause);
        SK::Net::NetFeed::Instance().Announce(text);
    }
    if (NetBattleDebugEnabled()) {
        char line[192];
        snprintf(line, sizeof(line), "battle hit attackerSlot=%d victimSlot=%d cause=%d role=%d",
                 (int) attackerSlot, (int) victimSlot, (int) cause, (int) net.GetRole());
        NetBattleLog(line);
    }
}

// BattleHit duplicate-detection window (Bugfix round 2, 2026-12-19): a hit can
// be SEEN by only one machine (puppet overlap on the attacker's side vs the
// victim owner's own collision) - e.g. a ghost bomb contact or a shell replica
// that reaches the puppet a frame late. Either detector may emit the hit; this
// per-cause unordered-pair window (separate from KartBump's) swallows the far
// machine's detection of the same contact so the hit counts/banner once and
// the victim trigger is raised once. Reset on race start (OnRaceStart).
// ponytail: pure time window like KartBump, a pair grinding together re-fires
// after 30 ticks.
static int32_t sHitFiredTick[16][8][8];
static bool sHitInit = false;

static bool HitPairOpen(uint8_t cause, uint8_t a, uint8_t b) {
    if (cause >= 16) {
        cause = 0;
    }
    if (!sHitInit) {
        for (int c = 0; c < 16; c++) {
            for (int a2 = 0; a2 < 8; a2++) {
                for (int b2 = 0; b2 < 8; b2++) {
                    sHitFiredTick[c][a2][b2] = SK::Net::kKeyAbsent;
                }
            }
        }
        sHitInit = true;
    }
    if (a >= 8 || b >= 8) {
        return false;
    }
    // Bugfix round 4: the window is ORDERED (attacker, victim), not unordered.
    // The same hit emitted by either machine always carries the same ordered
    // pair (semantic attacker/victim, not detector order), so it still dedupes;
    // but a mutual hard bump where BOTH karts spin out emits (B,A) on one
    // machine and (A,B) on the other - two real hits that an unordered table
    // collapsed into one. Self-hits (a == b) use the diagonal cell naturally.
    // Expiry mirrors KartBumpWindowOpen (wrap -> expired).
    const int32_t last = sHitFiredTick[cause][a][b];
    if (last == SK::Net::kKeyAbsent) {
        return true;
    }
    const int32_t since = gTickCounter - last;
    return since >= SK::Net::kBumpWindowTicks || since < 0;
}

static void HitPairMark(uint8_t cause, uint8_t a, uint8_t b) {
    if (cause >= 16) {
        cause = 0;
    }
    if (a < 8 && b < 8) {
        sHitFiredTick[cause][a][b] = gTickCounter;
    }
}

// Which vanilla trigger the victim's owner machine must raise when it receives a
// BattleHit it could not observe itself (Bugfix round 2). 0 = no trigger (unknown
// cause). Mapping mirrors actors.c/race_logic.c: green = LOW_TUMBLE, red/blue =
// HIGH_TUMBLE, banana = HIT_BANANA, fake box / ghost bomb = VERTICAL_TUMBLE,
// star = HIT_BY_STAR.
static s32 BattleHitTrigger(uint8_t cause) {
    switch (cause) {
        case (uint8_t) SK::Net::NetItem::GreenShell:
        case (uint8_t) SK::Net::NetItem::TripleGreenShell:
            return LOW_TUMBLE_TRIGGER;
        case (uint8_t) SK::Net::NetItem::RedShell:
        case (uint8_t) SK::Net::NetItem::TripleRedShell:
        case (uint8_t) SK::Net::NetItem::BlueSpinyShell:
            return HIGH_TUMBLE_TRIGGER;
        case (uint8_t) SK::Net::NetItem::Banana:
        case (uint8_t) SK::Net::NetItem::BananaBunch:
            return HIT_BANANA_TRIGGER;
        case (uint8_t) SK::Net::NetItem::FakeItemBox:
        case SK::Net::kBattleHitGhostBomb:
            return VERTICAL_TUMBLE_TRIGGER;
        case SK::Net::kBattleHitStar:
            return HIT_BY_STAR_TRIGGER;
        case SK::Net::kBattleHitBump:
            return 0; // victim owner spins out locally; no remote trigger needed
        default:
            return 0;
    }
}

// v26 hit feed / Battle damage relay: one landed hit so every peer shows the
// banner and bumps its hit counters. In Battle, the victim's OWNER machine also
// raises the vanilla trigger on receipt when it could not observe the hit itself.
// attackerPid/victimPid are playerIds; cause is a NetItem id or
// kBattleHitStar/kBattleHitGhostBomb. The emitter applies locally, then relays one
// BattleHit event with its localSlot as the echo-origin tag so it ignores its own
// relayed echo. Either detector may emit (the victim's own collision, or the
// attacker's puppet overlap); HitPairOpen dedupes simultaneous detections.
extern "C" void NetReportBattleHit(s32 attackerPid, s32 victimPid, s32 cause) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline || net.GetState() != SK::Net::SessionState::Racing) {
        return;
    }
    if (attackerPid < 0 || attackerPid >= NUM_PLAYERS || victimPid < 0 || victimPid >= NUM_PLAYERS) {
        return;
    }
    // Bugfix round 4: a Star/Boo kart takes no damage (vanilla masks the
    // TRIGGERS in apply_triggers while either effect bit is set), so no
    // balloon is lost - no hit shows in the feed/counters. The victim's
    // mirrored effects bits on a puppet make this decision valid on the
    // attacker's machine too.
    if (gPlayers[victimPid].effects & (STAR_EFFECT | BOO_EFFECT)) {
        return;
    }
    const uint8_t localSlot = net.LocalSlot();
    const uint8_t attackerSlot =
        (uint8_t) (attackerPid == 0 ? localSlot : (attackerPid <= (s32) localSlot ? attackerPid - 1 : attackerPid));
    const uint8_t victimSlot =
        (uint8_t) (victimPid == 0 ? localSlot : (victimPid <= (s32) localSlot ? victimPid - 1 : victimPid));
    if (attackerSlot >= SK::Net::kMaxPlayers || victimSlot >= SK::Net::kMaxPlayers) {
        return;
    }
    // Bugfix round 3: attackerPid == victimPid is a SELF-hit (own banana/fake
    // box/shell); it is allowed through so the feed can show "X hit themselves".
    // Bugfix round 2: any detector may emit now - the victim's owner when its
    // own collision resolved, or the attacker's machine when its puppet prune
    // saw the overlap first. The shared per-cause window keeps it to one hit.
    const uint8_t itemCause = (uint8_t) cause;
    if (!HitPairOpen(itemCause, attackerSlot, victimSlot)) {
        return;
    }
    HitPairMark(itemCause, attackerSlot, victimSlot);
    ApplyBattleHit(net, attackerSlot, victimSlot, itemCause);
    SK::Net::EventPayload ev{};
    ev.type = (uint8_t) SK::Net::ItemEvent::BattleHit;
    ev.slot = attackerSlot;
    ev.targetSlot = victimSlot;
    ev.itemId = itemCause;
    ev.extra = (int32_t) localSlot; // echo-origin tag: emitter ignores its echo
    net.BroadcastItemEvent(ev);
}

// func_8007B040 (update_objects.c) Boo hook: the local window scan found no
// victim, so ask the event-stream mirror for a remote slot holding an item.
// Returns 1 and *outItem (game ITEM_* value) on success; 0 => empty grant.
extern "C" int NetBooStealTarget(s32 playerId, s32* outItem) {
    if (outItem != nullptr) {
        *outItem = 0;
    }
    if (playerId != 0) {
        return 0; // this machine's karts: only playerId 0 exists on a guest,
                  // and on a host the local scan already covers CPU fillers
    }
    s32 item = 0;
    if (SK::Net::NetPuppet::Instance().BooStealGrant(playerId, &item) < 0) {
        return 0;
    }
    if (outItem != nullptr) {
        *outItem = item;
    }
    return 1;
}

namespace SK::Net {

namespace {

uint64_t NowMs() {
    return (uint64_t) std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Lerp speed toward the snapshot rate while running at game framerate.
// Deliberately the SAME alpha on all three axes. Vertical was briefly stiffer
// (0.8) to stop the horizontal constant flattening a drift hop, and that is what
// produced "the kart floats down into the ground": height is the one axis whose
// target is a raw surface altitude, so a fast vertical follow y-snaps the puppet
// onto whatever stale height the snapshot carried instead of easing there. The
// flattened hop was the honest symptom of interpolating a value that should not
// be interpolated at all; the fix is to stop mirroring height, not to chase it.
//
// This is a per-FRAME constant, so the netplay 60 Hz pacing halves its smoothing
// window (about 133 ms of lag at 30 fps, 66 ms at 60). That is the right direction
// - the target is a stale snapshot, so tracking it sooner is tracking it better -
// and the snapshots themselves now arrive in twice as many, half as large steps.
// Not frame-rate normalised on purpose: doing so would just re-pick this number
// against a feel nobody has measured yet. If remote karts read as jittery at
// 60 fps, the fix is a time-based alpha (1 - powf(1 - kFollowAlpha, dt / 33.33))
// measured off NowMs(), not a smaller constant.
constexpr float kFollowAlpha = 0.25f;
// Beyond this distance teleport instead of sliding (fresh takeover, respawn).
constexpr float kSnapDistance = 4000.0f;

// Speed-scaled follow (high-CC smoothing). The plain follow step moves the kart a
// fixed fraction of the gap per frame, so the gap a kart falls behind grows with
// its speed: at 1000 CC the kart covers ~6.7x vanilla distance per frame, the
// drawn kart lags further each frame, and the error only resolves when the next
// snapshot lands - a visible catch-up snap. Scaling the follow fraction by the
// kart's actual speed keeps the per-frame error bounded at any CC. The scale is
// FLOORED at 1.0: a kart at or below the reference speed follows exactly as it does
// today (vanilla races are byte-identical), and only a kart moving FASTER than the
// reference gets a proportionally tighter follow. The reference is a vanilla 150 CC
// top speed in engine units per frame. Clamped at 1.0 on the fraction so a wild
// value can never overshoot past the target.
constexpr float kFollowSpeedRef = 4.0f; // ~vanilla 150 CC top speed, units/frame
inline float SpeedScaledFollowAlpha(float baseAlpha, float speed) {
    if (speed <= 0.0f) {
        return baseAlpha; // no motion yet (spawn/handoff): behave exactly as before
    }
    float scale = speed / kFollowSpeedRef;
    if (scale < 1.0f) {
        scale = 1.0f; // never loosen below today's follow
    }
    if (scale > 4.0f) {
        scale = 4.0f; // bound the tightening so a teleport-ish spike cannot yank
    }
    // Never let the scaling push the fraction past 1.0 (would overshoot the target).
    float a = baseAlpha * scale;
    if (a > 1.0f) {
        a = 1.0f;
    }
    return a;
}

// Slot -> playerId bijection: local player always drives playerId 0 (the
// camera slot in SCREEN_MODE_1P); remote slots take 1..7 in slot order.
// The slot == localSlot case must not fall through to "slot": that would map
// a guest's own events onto the host's puppet, defeating the echo filter in
// ApplyRemoteItems (the host relays every event to all peers, sender
// included) and make a guest hit itself with its own items.
int8_t PlayerIdForSlot(uint8_t slot, uint8_t localSlot) {
    if (slot == localSlot) {
        return 0;
    }
    return (int8_t) (slot < localSlot ? slot + 1 : slot);
}

// ---- Client-server Phase 1 (host drives guest physics from received input) ----
// Last InputPayload sequence already applied to a slot's pad, so an edge (item
// press / release) fires once instead of on every replayed frame between packets.
static uint32_t sAppliedInputSeq[kMaxPlayers] = { 0 };

// Non-zero when the experimental client-server path is live for THIS host: the
// owner cvar is on AND we are hosting. Guests return 0 - they still run their own
// physics until a later phase, so both screens are expected to diverge during
// Phase 1 testing. Reads the cvar each call; toggling mid-race is undefined.
extern "C" int NetClientServerHostActive(void) {
    if (CVarGetInteger("gNetClientServer", 0) == 0) {
        return 0;
    }
    return SK::Net::NetSession::Instance().GetRole() == SK::Net::Role::Host ? 1 : 0;
}

// Button EDGES seen on our own pad since the last Input packet. Accumulated once
// per engine frame in NetRecordLocalEdges and drained by the Input provider below.
static SK::Net::InputEdgeLatch sLocalEdges;

// Called from read_controllers() (main.c) right after the pads are refreshed, and
// therefore BEFORE the simulation consumes any of them - check_player_use_item
// clears buttonPressed's Z_TRIG bit the moment it fires an item, so sampling the
// edge later would miss it outright. OR-ing makes this idempotent, which matters
// because read_controllers runs twice on a pause frame.
extern "C" void NetRecordLocalEdges(void) {
    const struct Controller& pad = gControllers[0];
    sLocalEdges.Accumulate(pad.buttonPressed, pad.buttonDepressed, pad.stickPressed);
}

// 1 when playerId is a guest kart THIS HOST simulates from network input - i.e. a
// kart Phase 1 deliberately flipped to PLAYER_HUMAN so the pad drives its physics.
// Vanilla contains a handful of "every PLAYER_HUMAN is a human sitting at THIS
// machine" assumptions - the race-finish cascade in func_8028EF28 (race end,
// retire, spin-out the runner-up) and the hot-seat pause/camera loop in
// func_8028F970 - that a guest kart must keep NOT matching, exactly as puppets
// (type-stripped) never matched them. First rig run proved it: a leading guest
// finishing on the host took the human-finisher path and froze the field
// (owner: "Luigi suddenly stopped"). GATE new human-gated vanilla code on this.
extern "C" int NetHostGuestKart(s32 playerId) {
    if (playerId <= 0 || playerId >= NUM_PLAYERS) {
        return 0; // 0 is the host's own human; nothing above 7 is a guest row
    }
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() != SK::Net::Role::Host || !net.ClientServerRace()) {
        return 0;
    }
    // PLAYER_HUMAN is the marker that separates host-driven guest karts from the
    // CPU filler karts sharing the same rows; HandLostKartToAI restores PLAYER_CPU
    // on a driver drop, which un-marks the kart here automatically.
    return (gPlayers[playerId].type & PLAYER_HUMAN) != 0 ? 1 : 0;
}

// Movement achieved per frame by a puppet, for kart-vs-kart contact. See the
// declaration in racing/race_logic.h for the contract; the reason it exists at
// all is that a puppet's pl->velocity stays 0 (writing it would feed vanilla's
// ungated movement integrator), which made every remote kart look parked to the
// bump physics - a rear-end and a head-on hit were indistinguishable.
extern "C" int NetKartVelocity(s32 playerId, f32 out[3]) {
    if (!NetIsPuppetPlayer(playerId)) {
        return 0;
    }
    const f32* v = SK::Net::NetPuppet::Instance().VelocityOf(playerId);
    if (v == nullptr) { // out of range for the per-player table
        return 0;
    }
    out[0] = v[0];
    out[1] = v[1];
    out[2] = v[2];
    return 1;
}

// 1 for the kart THIS machine's human owns on a client-server CLIENT (always
// playerId 0 - see PlayerIdForSlot). Under full host authority that kart is a
// PUPPET: the host simulates it and this machine only draws it, so locally it has
// no PLAYER_HUMAN and the engine's human-keyed paths would skip it. Vanilla's
// human-finisher branch in func_8028EF28 is precisely what ENDS a versus race on
// every machine, so race_logic.c must treat this kart as "a human that finished"
// again - it is the local player's kart, merely drawn from someone else's sim.
// Role+flag only, deliberately NOT sPuppetMask-gated: before the first puppet
// tick (and during a mid-race handoff) the kart is still PLAYER_HUMAN anyway, so
// the vanilla condition already covers those frames.
extern "C" int NetCsClientOwnKart(s32 playerId) {
    if (playerId != 0) {
        return 0;
    }
    auto& net = SK::Net::NetSession::Instance();
    return (net.GetRole() == SK::Net::Role::Client && net.ClientServerRace()) ? 1 : 0;
}

// (NetAuthoritativeSimPlayer is gone with the camera-cull gate itself: no culling
// on PC means every kart's physics runs every frame on every machine.)

// Called at the tail of read_controllers() (main.c), after the four physical pads
// have been refreshed, so a guest mapped onto gControllers[1..3] is not clobbered
// by update_controller for the rest of the frame. For every guest slot the host now
// owns (used + has live input), mark its kart PLAYER_HUMAN (clearing PLAYER_CPU) so
// the engine's human path reads the pad and steers off the kart's own heading - the
// exact mechanism the staff ghost uses (replays.c writes gControllerEight each frame
// to drive a PLAYER_HUMAN kart). Then copy the freshest InputPayload onto that pad:
// held fields (stick / held buttons) replay every frame so accelerate persists
// between packets; edge fields (pressed / depressed) are written only on a new
// sequence number, so an item press is not re-fired on the idle frames in between.
extern "C" void NetApplyRemotePads(void) {
    auto& net = SK::Net::NetSession::Instance();
    // Phase 2: keyed on the FROZEN per-race flag the host stamped into Start, not
    // the live cvar - the guests adopted that declaration, so the host must keep
    // driving their karts for the whole race even if the checkbox is flipped now.
    if (net.GetRole() != SK::Net::Role::Host || !net.ClientServerRace() ||
        net.GetState() != SK::Net::SessionState::Racing) {
        return;
    }
    const uint8_t localSlot = net.LocalSlot();
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        if (slot == localSlot || !net.Slot(slot).used || !net.HasLiveInput(slot)) {
            continue;
        }
        const int8_t pid = PlayerIdForSlot(slot, localSlot);
        if (pid <= 0 || pid >= NUM_PLAYERS) {
            continue; // pid 0 is the host's own human; no kart above 7 to drive
        }
        Player* pl = &gPlayers[pid];
        if (!(pl->type & PLAYER_EXISTS) || (pl->type & PLAYER_INACTIVE)) {
            continue; // not spawned yet / finished-and-removed
        }
        // Own its physics: human path runs, AI path does not. Flip from whatever the
        // layer left it (CPU at spawn; HandLostKartToAI restores CPU on a driver
        // drop) to HUMAN, and drop the puppet bit so item/thunder ownership follows
        // the sim to this host. Idempotent bit ops; safe every frame.
        if (!(pl->type & PLAYER_HUMAN)) {
            pl->type = (uint16_t) ((pl->type & ~PLAYER_CPU) | PLAYER_HUMAN);
        }
        sPuppetMask &= ~(1u << pid);
        const SK::Net::InputPayload* in = net.LatestInput(slot);
        if (in == nullptr) {
            continue;
        }
        struct Controller& c = gControllers[pid];
        c.rawStickX = (s16) in->rawStickX;
        c.rawStickY = (s16) in->rawStickY;
        c.button = in->button;
        c.stickDirection = in->stickDirection;
        if (in->seq != sAppliedInputSeq[slot]) {
            c.buttonPressed = in->buttonPressed;
            c.buttonDepressed = in->buttonDepressed;
            c.stickPressed = in->stickPressed;
            sAppliedInputSeq[slot] = in->seq;
        } else {
            c.buttonPressed = 0;
            c.buttonDepressed = 0;
            c.stickPressed = 0;
        }
    }
}

// Phase C (protocol v21): one window table for BOTH the emitter and the receiver,
// keyed by wire slots. Sharing it is what makes the echo filter free - a pair that
// this machine already reported, or already applied from the peer, is closed, and
// the far machine's report of the SAME contact lands inside the same window.
// Reset on race start; kKeyAbsent is "never fired".
static int32_t sBumpFiredTick[8][8];
static bool sBumpInit = false;

// Local kart (playerId 0 on every machine) -> this machine's slot, everyone else
// -> the slot the session assigned them. Inlined from SlotForPlayerId because that
// helper is defined below this point (same rule, no second copy of it).
static uint8_t BumpSlotForPid(s32 pid) {
    const uint8_t localSlot = SK::Net::NetSession::Instance().LocalSlot();
    return (uint8_t) (pid == 0 ? localSlot : (pid <= localSlot ? pid - 1 : pid));
}

static bool BumpClassicPeer() {
    using namespace SK::Net;
    NetSession& net = NetSession::Instance();
    return net.GetState() == SessionState::Racing && !net.ClientServerRace() && !net.IsSoloTest();
}

static bool BumpPairOpen(uint8_t a, uint8_t b) {
    if (!sBumpInit) {
        for (int a2 = 0; a2 < 8; a2++) {
            for (int b2 = 0; b2 < 8; b2++) {
                sBumpFiredTick[a2][b2] = SK::Net::kKeyAbsent;
            }
        }
        sBumpInit = true;
    }
    return SK::Net::KartBumpWindowOpen(sBumpFiredTick, a, b, gTickCounter);
}

static void BumpPairMark(uint8_t a, uint8_t b) {
    if (a > b) {
        const uint8_t t = a;
        a = b;
        b = t;
    }
    if (a < 8 && b < 8) {
        sBumpFiredTick[a][b] = gTickCounter;
    }
}

// Diagnostic bridge for kart-vs-kart contact (declared in race_logic.h). Called from
// func_802903D8 once THIS machine has already confirmed an overlap, so the ABSENCE of
// a line in one instance's log is itself the evidence: that machine never saw the
// contact at all. That is what distinguishes the two remaining explanations for
// "bumps and close passing look wrong" - the machines disagreeing about whether the
// karts touched, versus both seeing it and only one kart reacting - which no amount of
// reading the code has settled, so it gets measured instead.
// Throttled per unordered pair because the engine runs the overlap test every tick
// while a pair stays in contact, which is otherwise sixty lines a second per pair.
extern "C" void NetAudioLog(const char* line) {
    if (line == NULL || line[0] == '\0') {
        return;
    }
    SPDLOG_WARN("[AudioDbg] {}", line);
}

// Netplay Battle diagnostic bridge. Zero-cost when the cvar is off: callers
// guard their formatting with NetBattleDebugEnabled() first, so a disabled
// battle never builds a string or reformats args. WARN level matches the
// KartBump/NetDiag precedent (the runtime logger sits at warn in release).
extern "C" int NetBattleDebugEnabled(void) {
    return CVarGetInteger("gNetBattleDebug", 0) != 0 ? 1 : 0;
}

extern "C" void NetBattleLog(const char* line) {
    if (line == NULL || line[0] == '\0') {
        return;
    }
    SPDLOG_WARN("[NetBattle] {}", line);
}

extern "C" void NetLogKartContact(s32 idOne, s32 idTwo, f32 dist, f32 contactDist, f32 penetration, f32 relSpeed,
                                  s32 oneLocal, s32 twoLocal) {
    if (CVarGetInteger("gNetPuppetDebug", 0) == 0) {
        return;
    }
    if (idOne < 0 || idOne >= 8 || idTwo < 0 || idTwo >= 8) {
        return;
    }
    static s32 sContactLogTick[64] = { 0 };
    const s32 key = (idOne < idTwo) ? (idOne * 8 + idTwo) : (idTwo * 8 + idOne);
    // The gTickCounter >= test keeps a per-race counter reset from silencing the
    // diagnostic forever: with a wrapped-back counter the difference goes negative,
    // which would otherwise read as "logged recently".
    if (gTickCounter >= sContactLogTick[key] && gTickCounter - sContactLogTick[key] < 16) {
        return;
    }
    sContactLogTick[key] = gTickCounter;

    // Phase C: share the contact, never the pose. Every machine judges overlaps on
    // its own view, so the kart that gets shoved is often not on the same machine
    // as the kart that did the shoving - the other machine then sees "I hit him and
    // he didn't react". The event names the pair and nothing else; the receiver
    // raises the bump on ITS OWN kart (see ApplyRemoteItems) and never writes a
    // position, so the invariant at race_logic.c:1153 stands untouched.
    if (BumpClassicPeer()) {
        const uint8_t slotA = BumpSlotForPid(idOne);
        const uint8_t slotB = BumpSlotForPid(idTwo);
        if (BumpPairOpen(slotA, slotB)) {
            BumpPairMark(slotA, slotB);
            SK::Net::EventPayload ev{};
            ev.type = (uint8_t) SK::Net::ItemEvent::KartBump;
            ev.slot = slotA; // the guest relay rewrites this to the sender's slot
            ev.targetSlot = slotB;
            ev.extra = gTickCounter;
            SK::Net::NetSession::Instance().BroadcastItemEvent(ev);
        }
    }
    // relV is logged raw rather than classified against the 0.2 units/tick branch
    // threshold on purpose: the threshold lives in race_logic.c and must not be
    // duplicated here, and a copy that drifts makes the diagnostic lie.
    char line[192];
    snprintf(line, sizeof(line), "[KartContact] pair %d+%d dist=%.1f contact=%.1f pen=%.1f relV=%.2f local=%d/%d tick=%d",
             (int) idOne, (int) idTwo, dist, contactDist, penetration, relSpeed, (int) oneLocal, (int) twoLocal,
             (int) gTickCounter);
    // warn, not info: the runtime logger sits at warn in release builds, so an info
    // line never reaches the file this diagnostic is read from.
    SPDLOG_WARN("{}", line);
}

// Shortest-arc lerp on binary angles (uint16 wraps at 2pi). The alpha is a
// parameter (defaulting to the remote-puppet constant) so the client-server
// CLIENT's own puppet kart, which has no local sim to fight, can track its yaw
// at the same tight rate as its position - see the followAlpha comment in
// UpdatePuppets. Without this the kart's POSITION snaps in ahead of its FACING
// and a steering input reads as the kart sliding straight before turning.
uint16_t LerpAngle(uint16_t from, uint16_t to, float alpha = kFollowAlpha) {
    int16_t delta = (int16_t) (to - from);
    return (uint16_t) ((int32_t) from + (int32_t) ((float) delta * alpha));
}

// Scene changes wipe the world actor list, so a stored AText* can dangle.
// Return it only while it is still live, so callers respawn instead of
// dereferencing (or bPendingDestroy) freed memory.
AText* LiveTag(AText* tag) {
    if (tag == nullptr) {
        return nullptr;
    }
    for (auto& actor : GetWorld()->Actors) {
        if (actor.get() == tag) {
            return tag;
        }
    }
    return nullptr;
}

StatePayload SnapshotKart(Player* pl) {
    StatePayload p{};
    p.x = ToFix16(pl->pos[0]);
    p.y = ToFix16(pl->pos[1]);
    p.z = ToFix16(pl->pos[2]);
    p.angX = (int16_t) pl->rotation[0];
    p.angY = (int16_t) pl->rotation[1];
    p.angZ = (int16_t) pl->rotation[2];
    p.speed = ToFix16(pl->speed);
    p.lap = (uint8_t) (pl->lapCount < 0 ? 0 : pl->lapCount);
    // bits 0/1: drifting + inside rear tyre; bits 2-4: the three engine states
    // that drive squash/tumble rendering. Shell hits are NOT HIT_EFFECT: green
    // uses 0x400, red/blue use HIT_BY_ITEM_EFFECT.
    p.flags = (pl->effects & DRIFTING_EFFECT) ? (uint8_t) (1u | (pl->unk_0C0 < 0 ? 2u : 0u)) : 0;
    if (pl->effects & HIT_EFFECT) {
        p.flags |= 4u;
    }
    if (pl->effects & 0x400) {
        p.flags |= 8u;
    }
    if (pl->effects & HIT_BY_ITEM_EFFECT) {
        p.flags |= 16u;
    }
    if (pl->effects & LIGHTNING_EFFECT) {
        p.flags |= 32u;
        p.lightning = (uint8_t) (pl->unk_0B0 > 255 ? 255 : pl->unk_0B0);
    }
    if (pl->effects & 0x08000000) {
        p.flags |= 64u; // squish-recovery bounce tint
    }
    if (pl->effects & STAR_EFFECT) {
        p.flags |= 128u; // invincibility; shells pop harmlessly on our puppet
    }
    p.size = (uint8_t) (pl->size * 128.0f); // thunderbolt shrink (1.0 -> 128)
    p.tumbleFrame = (uint16_t) pl->unk_0A8;
    // v18: this kart's own slide/lean angle. Peers need the SIMULATED value, not
    // a guess: vanilla derives it (func_8002AE38) from the difference between
    // where the kart points and where it is travelling, and on a puppet both the
    // velocity and the steering accumulators are ~0, so recomputing it locally
    // would pin every remote kart dead-ahead - "stiff as a board, no leaning, no
    // side view when turning, no sliding". The renderer uses exactly this field
    // for body rotation (render_player.c:1208/:1281) and lean frames (:1207).
    p.lean = (int16_t) pl->unk_0C0;
    // v19: the steering accumulator that feeds it. The camera reads THIS, not the
    // lean angle: its drift branch swings the view by unk_078 alone (see the apply
    // side below), so a puppet that looks like it is drifting without this field
    // gets a parked, slow-tracking camera.
    p.steer = (int16_t) pl->unk_078;
    // v20: drift charge. driftState is the tier the particle colour is picked
    // from when a smoke puff spawns, driftDuration the counter that promotes the
    // puff to the bigger 32x32 sprite. Both live only in the movement path on the
    // machine simulating the kart, so peers (and a client driving its own puppet)
    // would otherwise never see past white smoke. driftDuration is clamped to 0x64
    // by vanilla (func_8002C11C), so it fits a byte.
    p.driftState = (uint8_t) (pl->driftState > 3 ? 3 : pl->driftState);
    p.driftTimer = (uint8_t) (pl->driftDuration > 0x64 ? 0x64 : (pl->driftDuration < 0 ? 0 : pl->driftDuration));
    // v24: engine-sound input. Emitted as the value the audio engine actually
    // reads (see NetProtocol.h: enginePitch); clamp to the u16 wire slot.
    p.enginePitch = (uint16_t) (pl->unk_098 < 0.0f ? 0.0f : (pl->unk_098 > 65535.0f ? 65535.0f : pl->unk_098 + 0.5f));
    if (pl->effects & BOO_EFFECT) {
        p.flags2 |= 1u; // boo: invisible + intangible to items
    }
    // v24: engine audio. THROTTLE is set/cleared inside the movement path a puppet
    // skips (player_accelerate/decelerate, player_controller.c:3391 etc.), and the
    // audio loop's idle/engine transitions key on it (func_800C5D04, func_800C6108).
    // Mirror the owner's bit so a puppet's engine sound drops and picks up with the
    // owner's throttle exactly like a CPU kart's.
    if (pl->kartProps & THROTTLE) {
        p.flags2 |= 2u;
    }
    // v25 battle: mirror the owner's balloon/ghost state. pid comes from the
    // Player array pointer (gPlayers is the base every call site uses).
    {
        const s32 pid = (s32) (pl - gPlayers);
        if (pid >= 0 && pid < NUM_PLAYERS) {
            p.balloons = (int8_t) gPlayerBalloonCount[pid];
            uint8_t packed = 0;
            for (int k = 0; k < 3; k++) {
                packed |= (uint8_t) ((gPlayerBalloonStatus[pid][k] & 3u) << (2 * k));
            }
            p.balloonStatus = packed;
            p.battleAlpha = (uint8_t) (pl->alpha < 0 ? 0 : (pl->alpha > 255 ? 255 : pl->alpha));
            if (pl->type & PLAYER_UNKNOWN_0x40) {
                p.flags2 |= 4u; // active, harmful ghost bomb
            }
            if ((pl->type & PLAYER_INVISIBLE_OR_BOMB) != 0 && (pl->type & PLAYER_UNKNOWN_0x40) == 0 &&
                gPlayerBalloonCount[pid] < 0) {
                p.flags2 |= 0x80u; // harmless post-detonation roaming ghost
            }
            if (pl->triggers & LOSE_BATTLE_EFFECT) {
                p.flags2 |= 8u; // fade-out (last balloon popped)
            }
            if (pl->triggers & BECOME_BOMB_EFFECT) {
                p.flags2 |= 16u; // fade-in of the ghost bomb
            }
            if (pl->kartProps & BECOME_INVISIBLE) {
                p.flags2 |= 32u; // particle pool cleared (fade phases)
            }
            if (pl->type & PLAYER_CINEMATIC_MODE) {
                p.flags2 |= 64u; // eliminated
            }
        }
    }
    // v29: mirror the vertical-tumble/explosion-crash effect used by the
    // ghost-bomb hit reaction. Without this bit peers show the bomb disappearing
    // instead of the owner's launch/stumble animation.
    if (pl->effects & UNKNOWN_EFFECT_0x1000000) {
        p.battleEffect = kBattleEffectVerticalTumble;
    }
    // The item window is the inventory between pickup and use (a held actor is
    // only spawned when the button is pressed), so this byte - not the actor
    // stream - is what tells peers who is holding what. Raw game ITEM_* value,
    // which for the replicated items is numerically identical to the wire
    // NetItem ids; item-agnostic on purpose, so a Boo can take a mushroom or
    // a thunderbolt exactly like vanilla's steal copies the window blindly.
    p.windowItem = (uint8_t) (pl->currentItemCopy & 0xFF);
    return p;
}

// Equip detection is narrower than HeldLike: only the state a freshly picked-up
// item sits in, and only the top-level actor. A triple parent or bunch counts
// as equipped while alive (state 0 is its first frame); their children report
// releases, never equips, so peers don't double-spawn what the replica parent
// spawns itself.
bool EquipLike(s16 type, s16 state) {
    switch (type) {
        case ACTOR_BANANA:
            return state == HELD_BANANA;
        case ACTOR_BANANA_BUNCH:
        case ACTOR_TRIPLE_GREEN_SHELL:
        case ACTOR_TRIPLE_RED_SHELL:
            return true; // one Equip per pickup, keyed on the actor appearing
        case ACTOR_GREEN_SHELL:
        case ACTOR_RED_SHELL:
        case ACTOR_BLUE_SPINY_SHELL:
            return state == HELD_SHELL;
        case ACTOR_FAKE_ITEM_BOX:
            return state == HELD_FAKE_ITEM_BOX;
        default:
            return false;
    }
}

// Held/free classifications for the item types we replicate. Every engine
// throw path (single press, triple child, AI filler) ends in exactly one of
// these transitions, which is what the per-frame watcher looks for.
bool HeldLike(s16 type, s16 state) {
    switch (type) {
        case ACTOR_BANANA:
            return state == HELD_BANANA || state == FIRST_BANANA_BUNCH_BANANA || state == BANANA_BUNCH_BANANA;
        case ACTOR_GREEN_SHELL:
        case ACTOR_RED_SHELL:
        case ACTOR_BLUE_SPINY_SHELL:
            return state == HELD_SHELL || state == RELEASED_SHELL || state == TRIPLE_GREEN_SHELL ||
                   state == TRIPLE_RED_SHELL;
        case ACTOR_FAKE_ITEM_BOX:
            return state == HELD_FAKE_ITEM_BOX;
        default:
            return false;
    }
}
bool FreeLike(s16 type, s16 state) {
    switch (type) {
        case ACTOR_BANANA:
            return state == DROPPED_BANANA;
        case ACTOR_GREEN_SHELL:
        case ACTOR_RED_SHELL:
        case ACTOR_BLUE_SPINY_SHELL:
            return state == MOVING_SHELL;
        case ACTOR_FAKE_ITEM_BOX:
            return state == FAKE_ITEM_BOX_ON_GROUND;
        default:
            return false;
    }
}
// States in which touching a RELEASED item removes it (the report side of the
// Consume event). Ground bananas count: vanilla flips DROPPED -> ON_GROUND
// after landing and both are hittable.
bool FreeHitState(s16 type, s16 state) {
    switch (type) {
        case ACTOR_BANANA:
            return state == DROPPED_BANANA || state == BANANA_ON_GROUND;
        case ACTOR_GREEN_SHELL:
        case ACTOR_RED_SHELL:
        case ACTOR_BLUE_SPINY_SHELL:
            return state == MOVING_SHELL || state == RED_SHELL_LOCK_ON || state == BLUE_SHELL_LOCK_ON ||
                   state == BLUE_SHELL_TARGET_ELIMINATED;
        case ACTOR_FAKE_ITEM_BOX:
            return state == FAKE_ITEM_BOX_ON_GROUND;
        default:
            return false;
    }
}
// Already playing a death animation: remote removals delete these outright so
// an item never keeps bouncing on one screen after vanishing on another.
bool DyingState(s16 type, s16 state) {
    switch (type) {
        case ACTOR_BANANA:
            return state == DESTROYED_BANANA;
        case ACTOR_GREEN_SHELL:
            return state == GREEN_SHELL_HIT_A_RACER;
        case ACTOR_RED_SHELL:
        case ACTOR_BLUE_SPINY_SHELL:
            return state == DESTROYED_SHELL;
        case ACTOR_FAKE_ITEM_BOX:
            return state == DESTROYED_FAKE_ITEM_BOX;
        default:
            return false;
    }
}
uint8_t NetItemForActor(s16 type); // defined below (needs the NetItem wire ids)
s32 OwnerPid(struct Actor* actor);
// Nearest live-or-dying copy of pid's free item to an impact position. Free
// items carry no per-instance id (a bunch scatters several same-type bananas
// for one owner), but every machine simulated the same actor from the same Use
// event, so the copy that mirrors the hit sits at (a frame of) that position.
struct Actor* FindFreeItemActorNear(s32 pid, uint8_t itemId, Vec3f pos) {
    struct Actor* best = nullptr;
    f32 bestDist = 1e30f;
    const size_t n = CM_GetActorSize();
    for (size_t i = 0; i < n; i++) {
        struct Actor* a = CM_GetActor(i);
        if (a == nullptr || a->flags == 0) {
            continue;
        }
        if (NetItemForActor(a->type) != itemId || OwnerPid(a) != pid) {
            continue;
        }
        if (!FreeHitState(a->type, a->state) && !DyingState(a->type, a->state)) {
            continue;
        }
        const f32 dx = a->pos[0] - pos[0];
        const f32 dy = a->pos[1] - pos[1];
        const f32 dz = a->pos[2] - pos[2];
        const f32 d = dx * dx + dy * dy + dz * dz;
        if (d < bestDist) {
            bestDist = d;
            best = a;
        }
    }
    return best;
}
// Wire ids double as "is this a replicated item": 0 means not one. Triple
// shell parents and banana bunches ride too: a replica parent makes the engine
// spawn and orbit the real child actors around the puppet all by itself.
uint8_t NetItemForActor(s16 type) {
    switch (type) {
        case ACTOR_BANANA:
            return (uint8_t) NetItem::Banana;
        case ACTOR_BANANA_BUNCH:
            return (uint8_t) NetItem::BananaBunch;
        case ACTOR_GREEN_SHELL:
            return (uint8_t) NetItem::GreenShell;
        case ACTOR_TRIPLE_GREEN_SHELL:
            return (uint8_t) NetItem::TripleGreenShell;
        case ACTOR_RED_SHELL:
            return (uint8_t) NetItem::RedShell;
        case ACTOR_TRIPLE_RED_SHELL:
            return (uint8_t) NetItem::TripleRedShell;
        case ACTOR_BLUE_SPINY_SHELL:
            return (uint8_t) NetItem::BlueSpinyShell;
        case ACTOR_FAKE_ITEM_BOX:
            return (uint8_t) NetItem::FakeItemBox;
        default:
            return 0;
    }
}
// Owning kart of a replicated item actor. The structs disagree on where
// playerId lives: banana and bunch parent 0x10 (inside the rot union), shell
// and triple parent 0x14, fake box an f32 at 0x24.
s32 OwnerPid(struct Actor* actor) {
    switch (actor->type) {
        case ACTOR_BANANA:
        case ACTOR_BANANA_BUNCH:
            return (s32) ((struct BananaActor*) actor)->playerId;
        case ACTOR_FAKE_ITEM_BOX:
            return (s32) ((struct FakeItemBox*) actor)->playerId;
        default:
            return (s32) ((struct ShellActor*) actor)->playerId;
    }
}
// playerId -> lobby slot (inverse of PlayerIdForSlot; grid/playerId 0 is the
// local human whatever slot it drives).
uint8_t SlotForPlayerId(s32 pid, uint8_t localSlot) {
    return (uint8_t) (pid == 0 ? localSlot : (pid <= localSlot ? pid - 1 : pid));
}

} // namespace

// Pops moving shells that visually overlap a puppet kart (definition in the
// item-sync section below).
static void PruneItemsInsidePuppets();
static void BroadcastFreeConsume(struct Actor* actor);
static void DropHeldActorsOf(int pid, uint8_t itemId); // defined with the Boo helpers

NetPuppet& NetPuppet::Instance() {
    static NetPuppet instance;
    return instance;
}

int8_t NetPuppet::SlotToPlayerId(uint8_t slot, uint8_t localSlot) {
    return PlayerIdForSlot(slot, localSlot);
}

uint32_t NetPuppet::PuppetMask() const {
    return sPuppetMask;
}

// Undo the fixed race pacing, putting back exactly the local values that were in
// place before the race started. Both dials are restored together: leaving
// gTickLogic at 1 (or 2) after restoring the player's own fps would change their
// offline speed forever.
void NetPuppet::DisableRacePacing(const char* why) {
    if (!mRacePacingOn) {
        return;
    }
    mRacePacingOn = false;
    mPaceFallback30 = false;
    GameEngine::NetplayFpsOverride = 0; // back to the player's own setting
    gTickLogic = mSavedTickLogic;
    mPaceFrames = 0;
    mPaceSinceMs = 0;
    mPaceLowWindows = 0;
    SPDLOG_WARN("[Net] netplay pacing off ({}): {} fps x {} ticks", why, mSavedInterpFps, mSavedTickLogic);
}

void NetPuppet::Tick() {
    NetSession& net = NetSession::Instance();

    // The net Grand Prix's podium ceremony has no engine-owned ending: vanilla
    // single-player hands it to the results/cup machinery to retire, which a net
    // session never enters. So this layer owns the exit. Held in CEREMONY FRAMES
    // because the ceremony's entire animation - cutscene shots, fireworks, the
    // CheepCheep's jump and the trophy it drops - advances once per rendered
    // frame: a wall-clock timer on this uncapped port always overtook it and cut
    // the sequence off (owner: "cuts right after the podium hop, no trophy").
    // Frame-locking makes the hold exact at any framerate.
    if (mCeremonyActive) {
        if (gGamestate == ENDING) {
            mCeremonySeen = true;
            if (!mCeremonyExiting) {
                if (mCeremonyFrames < kCeremonyHoldFrames) {
                    mCeremonyFrames++;
                } else {
                    // The ceremony's audio runs as TWO sequence players (the
                    // buildup on player 0, the 1st-3rd / 4th-8th fanfares on
                    // player 1). Vanilla's own finale fades both before leaving
                    // (func_8028FBD4 -> func_800CA330/func_800CA388); going
                    // straight to gGotoMenu skipped that and left the two award
                    // themes still playing OVER the main menu music.
                    func_800CA330(25); // fade out the ceremony sequence players
                    func_800CA388(25); // and their volume scales
                    gGotoMenu = START_MENU_FROM_QUIT;
                    gMenuSelection = START_MENU;
                    mCeremonyExiting = true;
                }
            }
            if (!mCeremonyExiting) {
                // Hold the ceremony's exit gate SHUT every frame while the net
                // layer still owns the ending (func_8009CE64's ceremony branch
                // is likewise guarded). setup_podium_ceremony itself asks for
                // exactly this value, so holding it just means "not told to end
                // yet". No button-skip: it cut every ceremony (owner request).
                gGotoMenu = 0xFFFF;
            }
            // Exiting: leave gGotoMenu exactly as set. The ceremony's render
            // loop needs its four black frames to act on it; the gate stays
            // owned until the gamestate actually flips.
        } else if (mCeremonySeen) {
            mCeremonyActive = false; // the ceremony ran and left (or something did)
            mCeremonySeen = false;
            mCeremonyExiting = false;
            mCeremonyFrames = 0;
        }
        // Not ENDING yet and never seen: still inside the quit transition that
        // was armed on the same frame as the hold. Wait for it.
    }

    // Client-server Phase 2: while no race is live the host publishes its cvar
    // choice into the session, where StartRace freezes it into the Start packet.
    // From then on EVERY decision below reads the frozen session flag, never the
    // cvar: the clients adopted the host's declaration for this race, so a host
    // that toggled mid-race would otherwise run physics the guests were never told
    // about (and stop broadcasting karts they are still puppeting).
    if (net.GetRole() == Role::Host && !net.RaceSceneLive()) {
        net.SetClientServerMode(NetClientServerHostActive() != 0);
    }

    // RaceSceneLive() also covers a GP intermission: between Grand Prix races the
    // scene stays loaded (the next track is hot-swapped underneath it), so the
    // puppet layer and the state emitter must not tear down and rebuild.
    bool racing = net.GetRole() != Role::Offline && net.RaceSceneLive();
    if (net.BattleResultHold()) {
        // Keep the ended Battle scene and puppet layer loaded while simulation is
        // stopped by `race_logic_loop`. A new Start arms a fresh scene instead.
        DisableRacePacing("battle result");
        return;
    }
    // A mid-race join (v9) holds its scene build until the Handoff lands: the
    // character table and the spawn tile both need the briefing. The host's AI
    // kart keeps running on every other screen in the meantime.
    if (racing && net.AwaitingHandoff()) {
        racing = false;
    }
    if (racing && net.StartSeq() != mStartSeqSeen) {
        // A race was armed - the first one, or the next Grand Prix track. Re-run
        // the race-entry setup: it resolves the track from the session hash and
        // triggers the scene change, and rebuilds the grid and puppet tables for
        // the fresh field.
        mStartSeqSeen = net.StartSeq();
        OnRaceStart(net);
    } else if (racing && !mRacing) {
        OnRaceStart(net);
    } else if (!racing && mRacing) {
        Reset();
    }

    // Netplay FIXED race pacing. The simulation advances once per RENDERED frame
    // (`gTickLogic` times), so the logic rate is (achieved fps x gTickLogic). Any
    // per-machine difference in that product - a local FPS slider, Match Refresh
    // Rate, vsync clamping, or the Tools Game Speed buttons - diverges the two
    // machines for the whole race. Therefore a live net race pins the product to
    // exactly 60 logic steps per wall-clock second for everyone:
    //   60 fps x 1 tick normally,
    //   30 fps x 2 ticks as the durable fallback if this machine cannot hold 60.
    // Both products are 60/s, so a slow machine and a fast one still advance the
    // simulation at the same fixed rate. The local dials are re-asserted every
    // frame while racing (so mid-race slider edits are inert) and restored exactly
    // at race end.
    // ponytail: frame-rate-based pacing with a fallback is the simplest thing that
    // keeps both machines at 60 logic/s; an unevenly slow machine (e.g. a steady
    // 45 fps) is the accepted ceiling until a wall-clock fixed-step accumulator
    // replaces the per-frame gTickLogic loop. One PC can fall in that gap.
    {
        if (!racing) {
            DisableRacePacing("race over");
        } else if (!mRacePacingOn) {
            mRacePacingOn = true;
            mPaceFallback30 = false;
            mSavedInterpFps = CVarGetInteger("gInterpolationFPS", 30);
            mSavedTickLogic = gTickLogic;
            // Set through the engine's override, NOT by writing gInterpolationFPS:
            // that cvar is persisted to config.yml, while gTickLogic is not. A race
            // cut off by a quit must not leave the next offline launch at the wrong
            // pacing. See GameEngine::NetplayFpsOverride / GetInterpolationFPS().
            GameEngine::NetplayFpsOverride = kNetPaceFps;
            gTickLogic = kNetPaceTicksPerFrame;
            mPaceFrames = 0;
            mPaceSinceMs = 0;
            mPaceLowWindows = 0;
            mPaceAppliedMs = NowMs();
            SPDLOG_WARN("[Net] netplay pacing FIXED: {} fps x {} ticks -> {} logic steps/s ({} fps x {} tick)",
                        mSavedInterpFps, mSavedTickLogic, (unsigned) kNetLogicStepsPerSec, kNetPaceFps,
                        kNetPaceTicksPerFrame);
        } else {
            // Re-assert both dials every frame: no menu slider, cvar, or Tools
            // button may change the simulation rate mid-race.
            GameEngine::NetplayFpsOverride = mPaceFallback30 ? kNetFallbackFps : kNetPaceFps;
            gTickLogic = mPaceFallback30 ? kNetFallbackTicksPerFrame : kNetPaceTicksPerFrame;
            if (!mPaceFallback30) {
                // Watchdog: a machine that cannot sustain the 60 fps target would
                // run 60 x 1 = 60 only if it actually renders 60. Two consecutive
                // 500 ms windows below 55 fps switch to 30 fps x 2 ticks, which is
                // still 60 logic steps/s (not the old half-speed restore). Latch for
                // the rest of the race so the two rates can never flap.
                mPaceFrames++;
                if (mPaceSinceMs == 0) {
                    mPaceSinceMs = NowMs();
                } else if (const uint64_t span = NowMs() - mPaceSinceMs; span >= 500) {
                    const int achieved = (int) (mPaceFrames * 1000 / span);
                    mPaceFrames = 0;
                    mPaceSinceMs = NowMs();
                    if (achieved >= 55) {
                        mPaceLowWindows = 0;
                    } else if (++mPaceLowWindows >= 2) {
                        mPaceFallback30 = true;
                        mPaceFrames = 0;
                        mPaceSinceMs = 0;
                        mPaceLowWindows = 0;
                        SPDLOG_WARN("[Net] pacing fallback after {} ms: only {} fps achieved -> 30 fps x 2 ticks "
                                    "(still 60 logic steps/s)",
                                    (unsigned) (NowMs() - mPaceAppliedMs), achieved);
                    }
                }
            }
        }
    }

    // Watchdog: the session still claims a race is live, but THIS machine has
    // been sitting on a menu for a while, so its scene is provably gone. Race-
    // scene liveness is derived from the session state (RaceSceneLive() reads
    // mState == Racing), and the only seam that ever put a finished race back
    // into Lobby was the Grand Prix one in race_logic.c - so a plain net race,
    // or a GP whose scene exited by any other route, left the session parked
    // in Racing/GpIntermission forever. Everything downstream then rotted: the
    // lobby heartbeat stops (rosters go stale, joiners see the wrong field),
    // Start refuses to arm a race, and the puppet never tears down. The engine
    // knows the truth - gGamestate - so watch it here, where that is visible.
    // Liveness is observed from the scene itself: the clock only starts after
    // this machine has actually stood in the race (or podium) scene for the
    // current session state. Between Start and a live scene the state machine
    // is legitimately on a menu while the track loads, and timing that would
    // abort valid races. Once the session state changes at all (Lobby restored,
    // new race armed), the latch resets.
    {
        const bool sessionThinksRacing =
            net.GetState() == SessionState::Racing || net.GetState() == SessionState::GpIntermission;
        const bool inSceneOrCeremony = gGamestate == RACING || gGamestate == ENDING || gGamestate == CREDITS_SEQUENCE;
        const uint8_t sessionState = (uint8_t) net.GetState();
        // Re-arm on ANY new observation window: a changed session state, or a
        // freshly armed race. The second case matters for the GP hot-swap -
        // race N+1 is armed while the session is still Racing, and the track
        // load may walk the gamestate off RACING for longer than the grace
        // window; without re-arming, that load would look like a lost scene.
        if (sessionState != mWatchdogState || net.StartSeq() != mWatchdogStartSeq) {
            mWatchdogState = sessionState;
            mWatchdogStartSeq = net.StartSeq();
            mSceneEntered = false;
            mMenuSinceMs = 0;
        }
        if (!sessionThinksRacing) {
            mMenuSinceMs = 0;
        } else if (inSceneOrCeremony) {
            mSceneEntered = true; // podium/ceremony holds count as "scene still here"
            mMenuSinceMs = 0;
        } else if (!mSceneEntered) {
            mMenuSinceMs = 0; // scene still loading - nothing to time yet
        } else if (mMenuSinceMs == 0) {
            mMenuSinceMs = NowMs();
        } else if (NowMs() - mMenuSinceMs > 2500) {
            mMenuSinceMs = 0;
            mSceneEntered = false;
            SPDLOG_INFO("[Net] race scene gone (gamestate {}), returning session to lobby", gGamestate);
            net.ReturnToLobby();
        }
    }
    // Host-lost reaction: when the host leaves (its socket dies mid-race or
    // mid-menu), the session's disconnect notice is stamped exactly once and
    // Leave() has already dropped us to Offline. The owner's ask: land back on
    // the MAIN MENU with the multiplayer page open, so the next session is one
    // click away. Only while a race scene is actually live on this machine -
    // a client that merely sat in the lobby is already "on the menu", and
    // yanking it would fight the track load. Latched per notice stamp so the
    // reaction fires once, not every frame while the notice is visible.
    {
        const uint64_t noticeMs = net.DisconnectNoticeMs();
        if (noticeMs != 0 && noticeMs != mHostLostHandledNoticeMs && net.GetRole() == Role::Offline &&
            (gGamestate == RACING || gGamestate == ENDING || gGamestate == CREDITS_SEQUENCE)) {
            mHostLostHandledNoticeMs = noticeMs;
            SPDLOG_INFO("[Net] host lost - returning client to the main menu");
            gIsInQuitToMenuTransition = 1;
            gQuitToMenuTransitionCounter = 5;
            gGotoMode = MAIN_MENU_FROM_QUIT;
            gTourComplete = false;
        }
    }
    if (mRacing) {
        UpdatePuppets(net);
        DrainBattleGhost(net); // v25 Battle: peer ghost-bomb resets -> clear puppet state
        ApplyPendingHandoff(net); // mid-race join: our own kart takes over a CPU's spot
        // (No self-kart reconciliation: see the Phase 2b note in the plan. The
        // client's own kart is authoritative for its own screen and is NEVER
        // dragged toward the host - that drag was pushing a locally-simulated kart
        // into local geometry and hazards, i.e. "stuck + random damage".)
        SyncPause(net);
        // Ranks are NOT synced here: the HUD copies the rank arrays earlier in
        // the same frame (func_80059C50 inside thread5_iteration), so a fix
        // applied from here lands one frame late on the badge - forever. See
        // NetSyncRanks(), hooked into race_logic.c at that seam.
        if (!net.IsSoloTest() && !net.GpHolding()) {
            // During a GP intermission the race is decided: no item traffic left
            // to exchange while everyone waits for the next track.
            SyncItems(net);
            ApplyRemoteItems(net);
            PruneItemsInsidePuppets(); // consume free items a puppet drives over
        }
        TickGrandPrix(net);
        TickBattle(net);
        Diag();
    }
}

// v25/v28 net Battle: begin the bomb -> explosion/smoke -> roaming-ghost
// transition on this machine. The owner and peers use the same frame count, so
// the visible conversion does not depend on packet timing.
void NetPuppet::BeginBattleGhostTransition(uint8_t slot) {
    if (slot >= kMaxPlayers) {
        return;
    }
    mBattleGhostTransition[slot] = kBattleGhostHitReactionFrames + kBattleGhostTransitionFrames;
    NetSession& net = NetSession::Instance();
    const int8_t pid = PlayerIdForSlot(slot, net.LocalSlot());
    if (pid < 0 || pid >= NUM_PLAYERS) {
        return;
    }
    Player* pl = &gPlayers[pid];
    // Keep the actual bomb visible during the hit reaction. The owner queued the
    // mutual vertical tumble at contact; do not inject triggers into a puppet.
    // Its launch animation arrives through the owner's mirrored battleEffect.
    pl->type |= PLAYER_UNKNOWN_0x40;
    pl->alpha = ALPHA_MAX;
    pl->triggers &= ~(LOSE_BATTLE_EFFECT | BECOME_BOMB_EFFECT);
    pl->kartProps &= ~BECOME_INVISIBLE;
    func_80056A40(pid, ALPHA_MAX);
    // The explosion/smoke starts only after the hit-reaction window. The shared
    // countdown then runs the existing transition phase for the same duration.
    if (mBattleGhostTransition[slot] <= kBattleGhostTransitionFrames) {
        pl->kartGraphics |= EXPLOSION;
        func_80062914(pl, 0, 0, 0);
        init_smoke_particle(pl->pos, 1.0f, 0);
    }
    if (NetBattleDebugEnabled()) {
        char line[160];
        snprintf(line, sizeof(line), "ghost transition start slot=%d pid=%d frames=%d", (int) slot, (int) pid,
                 (int) kBattleGhostTransitionFrames);
        NetBattleLog(line);
    }
}

// Complete the transition only when its countdown reaches zero. The owner and
// peers perform the same conversion, preserving presence/ownership bits so the
// harmless ghost can keep roaming and replicating.
bool NetPuppet::CompleteBattleGhostTransition(uint8_t slot) {
    if (slot >= kMaxPlayers || mBattleGhostTransition[slot] == 0) {
        return false;
    }
    if (mBattleGhostTransition[slot] > kBattleGhostTransitionFrames) {
        mBattleGhostTransition[slot] = BattleGhostTransitionNext(mBattleGhostTransition[slot]);
        if (mBattleGhostTransition[slot] == kBattleGhostTransitionFrames) {
            // Start the actual explosion/smoke phase only after both karts have
            // had their mutual tumble/launch reaction.
            NetSession& reactionNet = NetSession::Instance();
            const int8_t reactionPid = PlayerIdForSlot(slot, reactionNet.LocalSlot());
            if (reactionPid >= 0 && reactionPid < NUM_PLAYERS) {
                Player* reactionPlayer = &gPlayers[reactionPid];
                reactionPlayer->kartGraphics |= EXPLOSION;
                func_80062914(reactionPlayer, 0, 0, 0);
                init_smoke_particle(reactionPlayer->pos, 1.0f, 0);
            }
        }
        return false;
    }
    if (!BattleGhostTransitionComplete(mBattleGhostTransition[slot])) {
        mBattleGhostTransition[slot] = BattleGhostTransitionNext(mBattleGhostTransition[slot]);
        return false;
    }
    mBattleGhostTransition[slot] = 0;
    NetSession& net = NetSession::Instance();
    const int8_t pid = PlayerIdForSlot(slot, net.LocalSlot());
    if (pid < 0 || pid >= NUM_PLAYERS) {
        return false;
    }
    Player* pl = &gPlayers[pid];
    pl->type = (pl->type & ~(PLAYER_UNKNOWN_0x40 | PLAYER_START_SEQUENCE)) | PLAYER_INVISIBLE_OR_BOMB;
    pl->alpha = ALPHA_MAX;
    pl->triggers &= ~(LOSE_BATTLE_EFFECT | BECOME_BOMB_EFFECT);
    pl->kartProps &= ~BECOME_INVISIBLE;
    CM_DisplayBattleBombKart(pid, 0);
    if (NetBattleDebugEnabled()) {
        char line[160];
        snprintf(line, sizeof(line), "ghost transition complete slot=%d pid=%d", (int) slot, (int) pid);
        NetBattleLog(line);
    }
    return true;
}

// v25 net Battle: drain relayed BattleGhost events. A peer's ghost detonation
// (func_8008FC1C): start the same explosion transition as the owner.
void NetPuppet::DrainBattleGhost(NetSession& net) {
    uint8_t slot = kNoSlot;
    while (net.ConsumeBattleGhost(slot)) {
        if (slot >= kMaxPlayers) {
            continue;
        }
        const int8_t pid = PlayerIdForSlot(slot, net.LocalSlot());
        if (pid < 0 || pid >= NUM_PLAYERS || !NetIsPuppetPlayer(pid)) {
            continue; // our own kart: the local reset path already handled it
        }
        // Start the peer's transition instead of converting it instantly. The
        // owner and peers now share the same countdown and final conversion.
        BeginBattleGhostTransition((uint8_t) slot);
        if (NetBattleDebugEnabled()) {
            char line[160];
            snprintf(line, sizeof(line), "ghost detonate recv slot=%d pid=%d -> explosion transition", (int) slot,
                     (int) pid);
            NetBattleLog(line);
        }
    }
}

// race_logic.c seam: true once when this machine's Grand Prix has finished and
// its race scene should hand over to the podium ceremony (from there the engine
// lands back on the start menu, where the still-connected lobby waits).
extern "C" int NetGpShouldExitToLobby(void) {
    auto& net = SK::Net::NetSession::Instance();
    return net.GetRole() != SK::Net::Role::Offline && net.ConsumeGpExitToLobby() ? 1 : 0;
}

// v25 net Battle finale seam (race_logic.c func_8028FCBC top): true once when a
// BattleOver result landed on this machine and the race scene should drop back
// to the start menu. Consumes the session's one-shot flag and flips mState to
// Lobby so the still-connected roster resumes; the result survives in the
// session until the next Start resets it.
extern "C" int NetBattleShouldExitToLobby(void) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline || net.GpActive()) {
        return 0;
    }
    if (net.BattleResultHold()) {
        return 0; // frozen Battle result remains loaded until the host starts again
    }
    if (!net.ConsumeBattleExitToLobby()) {
        return 0;
    }
    net.EnterBattleResultHold();
    if (NetBattleDebugEnabled()) {
        char line[160];
        snprintf(line, sizeof(line), "battle exit seam role=%d winnerSlot=%d elimCount=%d",
                 (int) net.GetRole(), (int) net.BattleWinnerSlot(), (int) net.BattleElimCount());
        NetBattleLog(line);
    }
    return 1;
}

extern "C" int NetBattleResultHold(void) {
    return SK::Net::NetSession::Instance().BattleResultHold() ? 1 : 0;
}

// race_logic.c seam, called on the same frame as the quit-to-ceremony
// transition: setup_podium_ceremony() runs a few frames later (when the game
// state flips) and builds the podium field straight off
// gCharacterIdByGPOverallRank - the single-player GP's rank-to-character table.
// Both machines hold identical final standings (the host's GpOver totals), so
// seeding it here gives both rigs the same ceremony: winner on the top step.
// Standings beyond the field pad with the unused characters so the table stays
// a full permutation (func_802818BC scans all eight slots for the local driver).
void NetPuppet::FillPodiumCeremony(NetSession& net) {
    uint8_t order[kNumCharacters];
    const uint8_t n = net.GpStandings(order);
    bool used[kNumCharacters] = {};
    for (int i = 0; i < kNumCharacters; i++) {
        if ((uint8_t) i < n) {
            gCharacterIdByGPOverallRank[i] = (s8) order[i];
            used[order[i]] = true;
        } else {
            gCharacterIdByGPOverallRank[i] = -1;
        }
    }
    s8 next = 0;
    for (int i = 0; i < kNumCharacters; i++) {
        if (gCharacterIdByGPOverallRank[i] < 0) {
            while (next < (s8) kNumCharacters && used[next]) {
                next++;
            }
            gCharacterIdByGPOverallRank[i] = next < (s8) kNumCharacters ? next : (s8) i;
            if (next < (s8) kNumCharacters) {
                used[next] = true;
            }
        }
    }
    mCeremonyActive = true;
    mCeremonyFrames = 0;
    mCeremonyExiting = false;
    mCeremonySeen = false;
}

// menu_items.c gate: true for the ENTIRE net ceremony, including our own
// 4-frame exit window - the engine's ceremony-exit writer (func_8009CE64) must
// not touch gGotoMenu at all, so it cannot stomp the release value either.
extern "C" int NetCeremonyHolding(void) {
    return SK::Net::NetPuppet::Instance().CeremonyPending() ? 1 : 0;
}

// ceremony-loop gate (func_80281D00): like NetCeremonyHolding, but DROPS for
// our 4-frame exit - the loop's own pin would otherwise cancel the release.
extern "C" int NetCeremonyLoopPinned(void) {
    return SK::Net::NetPuppet::Instance().CeremonyPinned() ? 1 : 0;
}

extern "C" void NetFillPodiumCeremony(void) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline) {
        return;
    }
    SK::Net::NetPuppet::Instance().FillPodiumCeremony(net);
}

// Temporary diagnostic: while a net race runs, dump every 2 s the exact gates
// that keep human input from reaching gPlayers[0] (control attach requires
// D_8018D168 == 1 or PLAYER_START_SEQUENCE cleared; both come from the
// Lakitu countdown).
void NetPuppet::Diag() {
    static uint64_t sLast = 0;
    static uint32_t sFrames = 0;
    static s32 sLastRaceState = -999;
    sFrames++;
    if (gRaceState != sLastRaceState) {
        uint16_t pressedSum = 0;
        for (int i = 0; i < 8; i++) {
            pressedSum |= gControllers[i].buttonPressed;
        }
        SPDLOG_INFO("[NetDiag] STATE {} -> {} gamestate={} gotoMode={} demoMode={} demoUseCtrl={} menu={} "
                    "pressedSum={:04X}",
                    sLastRaceState, gRaceState, gGamestate, gGotoMode, gDemoMode, gDemoUseController,
                    gMenuSelection, pressedSum);
        sLastRaceState = gRaceState;
    }
    uint64_t now = NowMs();
    if (now - sLast < 2000) {
        return;
    }
    sLast = now;
    const Player& p0 = gPlayers[0];
    SPDLOG_INFO("[NetDiag] raceState={} type={:04X} speed={:.1f} pos=({:.0f},{:.0f},{:.0f}) greenlight={} D160={} "
                "paused={} btn={:04X} pressed={:04X} fps~{} lap={} lakitu={:04X} fx={:08X} timer={:.1f} "
                "p1spd={:.1f} p1type={:04X} screen={} mode={}",
                gRaceState, p0.type, p0.speed, p0.pos[0], p0.pos[1], p0.pos[2], D_8018D168, D_8018D160,
                gIsGamePaused, gControllers[0].button, gControllers[0].buttonPressed, sFrames / 2, p0.lapCount,
                p0.lakituProps, p0.effects, gCourseTimer, gPlayers[1].speed, gPlayers[1].type,
                gActiveScreenMode, gModeSelection);
    // One line per kart: the battle/bomb flags live per-player, so the "NPCs
    // turn into bombs" report needs the full grid, not just p0/p1.
    for (int i = 0; i < 8; i++) {
        const Player& p = gPlayers[i];
        SPDLOG_INFO("[NetDiag] p{} type={:04X} trig={:08X} kartProps={:04X} lakitu={:04X} alpha={} "
                    "unk222={} balloons={} speed={:.1f} lap={} pos=({:.0f},{:.0f},{:.0f})",
                    i, p.type, p.triggers, p.kartProps, p.lakituProps, p.alpha, p.unk_222,
                    gPlayerBalloonCount[i], p.speed, p.lapCount, p.pos[0], p.pos[1], p.pos[2]);
    }
    sFrames = 0;
}

// v12: THE ranking authority, and it is the HOST. Rank belongs to the KART
// (the character wearing it), not to whoever drives it: a kart that fell
// behind or whose driver went away goes stale, gets overtaken and sinks to
// LAST - it does not keep or gain a place for sitting still. The host therefore
// re-derives the order every tick from gCourseCompletionPercentByPlayerId
// (= laps + lap fraction, maintained by the engine for EVERY live kart it
// knows, including stream-fed puppets) and overwrites the engine's rank
// arrays with it - on the host itself first. The engine's own sort
// (update_race_position_data) ranks by -gTimePlayerLastTouchedFinishLine, a
// TIMESTAMP: a kart that stopped crossing the line keeps an old, small value
// and sorts FIRST, which is the exact backwards behaviour the owner reported
// ("he is a round behind and LAST, not first"). Clients overwrite their arrays
// with the host's stamps from the State packets; their own sort is fiction for
// karts they only puppet. Both sides feed one shared, unit-tested normaliser.
void NetPuppet::ComputeProgressRanks(uint8_t (&outRanks)[kMaxPlayers]) {
    // NormalizeRanks sorts by ASCENDING key; progress ranks DESCENDING, so the
    // key is inverted progress x 256 (a lap is 256 units; a dead kart sits at
    // -1000 progress = a huge key = last).
    int keys[kMaxPlayers];
    for (uint8_t a = 0; a < kMaxPlayers; a++) {
        keys[a] = a < NUM_PLAYERS && (gPlayers[a].type & PLAYER_EXISTS)
                      ? (s32) ((1000.0f - gCourseCompletionPercentByPlayerId[a]) * 256.0f)
                      : kKeyAbsent;
    }
    NormalizeRanks(keys, outRanks);
}

// GP race result, host only: the finish order as characters, kNoSlot-padded.
//
// Two sources, in this order, which is also what the players have been watching:
//  1. the karts that crossed the line, in arrival order - that IS their finishing
//     order, and it must match the "Finished" board's points column exactly;
//  2. everyone still out there when the closing timer expired, ordered by the same
//     authoritative progress order that feeds the HUD badges (never the engine's
//     timestamp sort).
// Scoring finishers by progress instead would risk disagreeing with the points the
// board already promised them: a kart that crossed first is then CPU-driven and
// keeps accruing progress, so its progress rank is not a reliable record of the
// photo finish.
void NetPuppet::ProvideRaceResult(ResultPayload& out) {
    uint8_t ranks[kMaxPlayers];
    ComputeProgressRanks(ranks);
    uint8_t place = 0;
    NetSession& net = NetSession::Instance();

    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        if (!(gPlayers[pid].type & PLAYER_EXISTS)) {
            continue;
        }
        const s32 character = gPlayers[pid].characterId;
        if (character < 0 || character >= (s32) kNumCharacters) {
            continue;
        }
        uint32_t previous = 0;
        for (uint8_t lap = 0; lap < 3; lap++) {
            const uint32_t completion = mLapCompletionCs[pid][lap];
            if (completion > previous) {
                out.lapTimeCs[character][lap] = completion - previous;
                previous = completion;
            } else {
                out.lapTimeCs[character][lap] = 0;
            }
        }
        out.totalTimeCs[character] = mLapCompletionCs[pid][2];
        if (out.totalTimeCs[character] == 0) {
            for (uint8_t i = 0; i < net.GpFinishCount(); i++) {
                if (net.GpFinishChar(i) == character) {
                    out.totalTimeCs[character] = net.GpFinishTimeCs(i);
                    break;
                }
            }
        }
        if (out.totalTimeCs[character] == 0) {
            out.totalTimeCs[character] = (uint32_t) (gCourseTimer * 100.0f + 0.5f);
        }
    }

    for (uint8_t i = 0; i < net.GpFinishCount() && place < kMaxPlayers; i++) {
        out.charOrder[place++] = net.GpFinishChar(i);
    }

    // Remaining karts, best progress first. ranks[] is already the permutation, so
    // walk it place by place and pick out the ones that never crossed.
    for (uint8_t wantRank = 0; wantRank < kMaxPlayers && place < kMaxPlayers; wantRank++) {
        for (uint8_t pid = 0; pid < kMaxPlayers; pid++) {
            if (pid >= NUM_PLAYERS || !(gPlayers[pid].type & PLAYER_EXISTS) || ranks[pid] != wantRank) {
                continue;
            }
            const s32 c = gPlayers[pid].characterId;
            if (c < 0 || c >= (s32) kNumCharacters) {
                continue;
            }
            bool alreadyIn = false;
            for (uint8_t i = 0; i < place; i++) {
                if (out.charOrder[i] == (uint8_t) c) {
                    alreadyIn = true;
                    break;
                }
            }
            if (!alreadyIn) {
                out.charOrder[place++] = (uint8_t) c;
            }
        }
    }
}

// Owner's rule: the first kart across the line starts a closing countdown for
// everybody still racing, and when it expires each racer is scored in the place
// it holds at that moment. So a GP race does NOT end when the host's field
// happens to stop: it ends when that timer runs out.
//
// The trigger is the engine's OWN finish marker rather than gRaceState or a lap
// count: func_8028EF28 tags a kart that has covered the race distance with
// PLAYER_CINEMATIC_MODE (func_8028EEF0), on the human and the CPU branch alike,
// and it is the condition the game itself treats as "this one is done". Reading
// gRaceState instead would never fire (a net race parks in RACE_CALCULATE_RANKS;
// RACE_FINISHED is only entered from VERSUS branches that key on a 2-4 player
// field), and reading lap counts would fire far too early: the engine keeps
// gLapCountByPlayerId and gPlayers[].lapCount synced TO EACH OTHER, so neither is
// a race distance. Puppets count too - their karts physically cross the line on
// this machine, which is the same bookkeeping the v12 progress ranks rely on.
// Race distance in Versus is three laps, which the engine hardcodes in
// func_8028EF28 ("lapCount == 3" on both the human and the CPU branch), so that is
// the rule used here rather than an invented one.
constexpr s32 kRaceLapDistance = 3;

void NetPuppet::TickGrandPrix(NetSession& net) {
    // Arm only on a field that is provably this race's: the light has gone green
    // AND every live kart is still behind the line (lap counters at or below zero,
    // they can go negative when a kart reverses over it). A GP advance arms the
    // next race while the PREVIOUS race's scene is still loaded and parked in
    // RACE_CALCULATE_RANKS with its lap counters at full distance, so a latch on
    // scene state alone would let those stale karts trip the closing timer the
    // instant the next track was armed - the "countdown starts by itself at the
    // beginning of track 2" symptom. Requiring a fresh field rather than a scene
    // state also cannot hang a race if a hot-swap happens to skip RACE_SETUP.
    if (!mRaceArmed && gRaceState == RACE_IN_PROGRESS) {
        bool fieldFresh = true;
        bool anyKart = false;
        for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
            if (!(gPlayers[pid].type & PLAYER_EXISTS)) {
                continue;
            }
            anyKart = true;
            if (gLapCountByPlayerId[pid] > 0) {
                fieldFresh = false;
                break;
            }
        }
        mRaceArmed = anyKart && fieldFresh;
        // Both machines spawn the same grid, so registering the characters standing
        // on it is a local-only way to make the championship board list every kart
        // from race 1 rather than only after it first scores something.
        if (mRaceArmed && net.GpActive()) {
            for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
                if (!(gPlayers[pid].type & PLAYER_EXISTS)) {
                    continue;
                }
                const s32 c = gPlayers[pid].characterId;
                if (c >= 0 && c < (s32) kNumCharacters) {
                    net.GpRegisterChar((uint8_t) c);
                }
            }
        }
    }
    // Battle entries use the match clock, never the race finish-line timer.
    if (net.IsBattleMode()) {
        return;
    }
    if (!net.GpActive() || net.GetRole() != Role::Host || !mRaceArmed) {
        return;
    }
    // Capture actual finish-line crossings for every kart, including puppets.
    // playerHUD only has four entries and must not be indexed by playerId here.
    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        if (!(gPlayers[pid].type & PLAYER_EXISTS)) {
            continue;
        }
        const s32 lap = gLapCountByPlayerId[pid];
        if (lap > 0 && lap > mLastLapCount[pid]) {
            const uint32_t completionCs = (uint32_t) (gTimePlayerLastTouchedFinishLine[pid] * 100.0f + 0.5f);
            for (s32 newLap = mLastLapCount[pid] + 1; newLap <= lap && newLap <= 3; newLap++) {
                // gLapCountByPlayerId starts at -1; only counts >= 1 are completed laps.
                if (newLap >= 1) {
                    mLapCompletionCs[pid][newLap - 1] = completionCs;
                }
            }
            mLastLapCount[pid] = lap;
        } else if (lap >= 0 && lap < mLastLapCount[pid]) {
            mLastLapCount[pid] = lap; // allow a later re-cross to update that lap
        }
    }
    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        if (!(gPlayers[pid].type & PLAYER_EXISTS)) {
            continue;
        }
        // gLapCountByPlayerId is the engine's own counter, incremented when the
        // kart physically crosses the line, and is maintained for human, CPU and
        // puppet karts alike. It deliberately does NOT use PLAYER_CINEMATIC_MODE:
        // func_8028EF28 raises that flag only on its human and CPU branches, and
        // UpdatePuppets strips PLAYER_CPU from guest-driven karts, so they would
        // never be seen finishing. gPlayers[].lapCount is out for the same reason
        // (this layer overwrites it from the puppet feed).
        if (gLapCountByPlayerId[pid] < kRaceLapDistance) {
            continue;
        }
        if (mFinishSeen & (1u << pid)) {
            continue; // already logged
        }
        mFinishSeen |= 1u << pid;
        if (net.GpFinishCount() == 0) {
            net.HostBeginGpClose(); // the first one starts everybody's countdown
        }
        const s32 c = gPlayers[pid].characterId;
        net.HostRecordGpFinish((uint8_t) (c >= 0 && c < (s32) kNumCharacters ? c : 0),
                               (uint32_t) (gCourseTimer * 100.0f + 0.5f));
    }
}

// Bug 33: host-authoritative time alive, indexed by lobby slot. Reset on every
// fresh race and session reset so a previous Battle cannot leak stats.
static uint32_t sBattleAliveCentiseconds[kMaxPlayers] = {};

// v25 net Battle match end. The host alone declares the winner: its engine
// update_player_battle_status() (race_logic.c) sees every kart's balloon
// count (its own karts locally, guest rows through the snapshot mirror),
// sets gPlayerWinningIndex and calls func_8028E028 -> RACE_FINISHED when one
// kart is left standing. Here the host detects that state, maps the winning
// playerId to its lobby slot, and sends one BattleOver carrying the winner +
// the elimination order it recorded as each kart hit -1. Clients never run
// the win block (race_logic.c gates it on NetIsHostRole); their HandleBattleOver
// flips the exit flag and the race_logic.c seam returns both screens to the
// live lobby.
void NetPuppet::TickBattle(NetSession& net) {
    if (!mRacing || !net.IsBattleMode() || net.GetRole() == Role::Offline) {
        return;
    }
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        CompleteBattleGhostTransition(slot);
    }
    // Capture characters throughout the match, before eliminated ghosts or the
    // scene teardown can erase the engine rows. This is local presentation data,
    // not wire traffic; both machines capture their mirrored field.
    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        if (!mBattlePart[pid] && !(gPlayers[pid].type & PLAYER_EXISTS)) {
            continue;
        }
        const int character = gPlayers[pid].characterId;
        if (character >= 0 && character < (int) kNumCharacters) {
            net.SetBattleResultCharacter(SlotForPlayerId(pid, net.LocalSlot()), (uint8_t) character);
        }
    }
    // Arm on a provably fresh field: the race is IN_PROGRESS and karts exist.
    if (!mBattlePartsKnown && gRaceState == RACE_IN_PROGRESS) {
        bool anyKart = false;
        for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
            if (gPlayers[pid].type & PLAYER_EXISTS) {
                mBattlePart[pid] = true;
                anyKart = true;
            }
        }
        mBattlePartsKnown = anyKart;
    }
    if (!mBattlePartsKnown) {
        return;
    }
    // Start the independent Battle match clock once the fresh field is live.
    net.HostBeginBattleTimer();
    // Bug 33: record each kart's time alive in host-authoritative centiseconds.
    // Eliminated karts keep their elimination timestamp; survivors use match end.
    const uint32_t elapsedCentiseconds = (uint32_t) (gCourseTimer * 100.0f);
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (!mBattlePart[i] || mBattleElimDone[i]) {
            continue;
        }
        sBattleAliveCentiseconds[SlotForPlayerId((s32) i, net.LocalSlot())] = elapsedCentiseconds;
    }

    // Record elimination order: first time a present kart's balloon count goes
    // negative. The engine's own PLAYER_CINEMATIC_MODE flip happens in
    // update_player_battle_status for the same condition; keying on the count
    // catches a guest kart the frame its mirror lands too.
    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        if (!mBattlePart[pid] || mBattleElimDone[pid]) {
            continue;
        }
        if (gPlayerBalloonCount[pid] < 0) {
            mBattleElimDone[pid] = true;
            if (mBattleElimCount < kMaxPlayers) {
                mBattleElimOrder[mBattleElimCount++] =
                        SlotForPlayerId(pid, net.LocalSlot());
            }
            if (NetBattleDebugEnabled()) {
                char line[160];
                snprintf(line, sizeof(line), "battle elim pid=%d slot=%d order=%d alive_left=?",
                         (int) pid, (int) mBattleElimOrder[mBattleElimCount - 1], (int) mBattleElimCount);
                NetBattleLog(line);
            }
        }
    }
    if (net.GetRole() != Role::Host || mBattleDone) {
        return; // clients only mirror; host is the only winner authority
    }

    // Bug 31: when every living participant is a CPU filler, end the match
    // instead of waiting for the engine's one-kart-left condition. Use lobby
    // occupancy for human ownership: remote humans can be puppets with neither
    // PLAYER_HUMAN nor PLAYER_CPU on this machine.
    int8_t battleBalloons[kMaxPlayers] = {};
    bool battlePresent[kMaxPlayers] = {};
    bool battleHumanParticipant[kMaxPlayers] = {};
    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        battleBalloons[pid] = gPlayerBalloonCount[pid];
        battlePresent[pid] = (gPlayers[pid].type & PLAYER_EXISTS) != 0;
        const uint8_t slot = SlotForPlayerId(pid, net.LocalSlot());
        battleHumanParticipant[pid] = slot < kMaxPlayers && net.Slot(slot).used;
    }
    const int8_t cpuOnlyWinner = BattleCpuOnlyWinner(battleBalloons, battlePresent, battleHumanParticipant);
    if (cpuOnlyWinner >= 0 && gRaceState != RACE_FINISHED) {
        gPlayerWinningIndex = cpuOnlyWinner;
        func_8028E028();
        if (NetBattleDebugEnabled()) {
            char line[160];
            snprintf(line, sizeof(line), "battle cpu-only end pid=%d slot=%d", (int) cpuOnlyWinner,
                     (int) SlotForPlayerId(cpuOnlyWinner, net.LocalSlot()));
            NetBattleLog(line);
        }
    }

    const bool timedOut = net.BattleTimerExpired();
    if (!timedOut && gRaceState != RACE_FINISHED) {
        return; // match still running
    }

    BattleOverPayload result{};
    result.elimCount = mBattleElimCount;
    int8_t balloonsBySlot[kMaxPlayers] = {};
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        balloonsBySlot[i] = -1;
    }
    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        if (!mBattlePart[pid]) {
            continue;
        }
        const uint8_t slot = SlotForPlayerId(pid, net.LocalSlot());
        balloonsBySlot[slot] = (int8_t) gPlayerBalloonCount[pid];
        if (!mBattleElimDone[pid]) {
            sBattleAliveCentiseconds[slot] = elapsedCentiseconds;
        }
    }
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        result.elimSlots[slot] = slot < mBattleElimCount ? mBattleElimOrder[slot] : kNoSlot;
        result.balloonsRemaining[slot] = (int8_t) std::max(0, (int) balloonsBySlot[slot] + 1);
        result.orderSlots[slot] = kNoSlot;
    }
    if (timedOut) {
        result.orderCount = BattleTimeoutOrder(balloonsBySlot, net.BattleParticipantMask(),
                                               mBattleElimOrder, mBattleElimCount, result.orderSlots);
        result.winnerSlot = result.orderCount > 0 ? result.orderSlots[0] : kNoSlot;
    } else {
        const s32 winnerPid = gPlayerWinningIndex;
        if (winnerPid < 0 || winnerPid >= NUM_PLAYERS) {
            return;
        }
        result.winnerSlot = SlotForPlayerId(winnerPid, net.LocalSlot());
        result.orderCount = BattleResultOrder(result, net.BattleParticipantMask(), result.orderSlots);
    }
    net.HostFinishBattle(result);
    mBattleDone = true;
}

void NetPuppet::SyncRanks(NetSession& net) {
    const bool host = net.GetRole() == Role::Host;
    const uint8_t localSlot = net.LocalSlot();
    uint8_t ranks[kMaxPlayers];
    if (!mRacing) {
        return; // lobby / spectator: no field here, the engine owns the ranks
    }
    mStampMask = 0;
    if (host) {
        ComputeProgressRanks(ranks);
    } else {
        // Guests: rank := the host's stamps - a stamped kart is placed exactly
        // where the host put it. A kart the host has no stamp for (its row got
        // out of the host's grid bookkeeping, e.g. right after a mid-race
        // takeover) takes the highest rank nobody holds, so the result stays a
        // permutation. NO renumbering: the host's number is copied verbatim.
        // (Normalising densely over the karts locally live here was the bug:
        // during a rejoin only this machine's own kart has spawned, so the
        // host's "3rd of 4" collapsed to "1st of 1" - owner LAN log 2026-11-27,
        // client line `engine[0] stamped[3]`.)
        uint8_t stamped[kMaxPlayers];
        bool present[kMaxPlayers];
        for (uint8_t pid = 0; pid < kMaxPlayers; pid++) {
            stamped[pid] = kNoRank;
            present[pid] = pid < NUM_PLAYERS && (gPlayers[pid].type & PLAYER_EXISTS);
            if (!present[pid]) {
                continue;
            }
            const uint8_t slot = (uint8_t) (pid == 0 ? localSlot : (pid <= (int) localSlot ? pid - 1 : pid));
            stamped[pid] = net.RankOfSlot(slot);
            if (stamped[pid] >= kMaxPlayers) {
                mStampMask |= 1u << slot;
            }
        }
        PlaceAtHostRanks(stamped, present, ranks);
    }
    // Nobody's place moves after they cross the line (see PlaceFinishers): pin the
    // finishers to their arrival places before the arrays are written. Both sides
    // hold the same finisher list (the host's GpFinish mirror), so host and guest
    // badges freeze to the same numbers.
    {
        bool present[kMaxPlayers];
        int characterOf[kMaxPlayers];
        for (uint8_t pid = 0; pid < kMaxPlayers; pid++) {
            present[pid] = pid < NUM_PLAYERS && (gPlayers[pid].type & PLAYER_EXISTS);
            characterOf[pid] = pid < NUM_PLAYERS ? gPlayers[pid].characterId : -1;
        }
        uint8_t finishChars[kMaxPlayers];
        const uint8_t nFinish = net.GpFinishCount();
        for (uint8_t i = 0; i < nFinish && i < kMaxPlayers; i++) {
            finishChars[i] = net.GpFinishChar(i);
        }
        PlaceFinishers(finishChars, nFinish, present, characterOf, ranks);
    }
    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        if (ranks[pid] == kNoRank) {
            continue;
        }
        gPlayers[pid].currentRank = (s16) ranks[pid];
        gGPCurrentRaceRankByPlayerId[pid] = ranks[pid];
        gGPCurrentRaceRankByPlayerIdDup[pid] = ranks[pid];
    }
    // The ranks are a permutation over the live field, so rewriting exactly
    // those LUT slots keeps gPlayerPositionLUT consistent with the rank arrays.
    for (s32 pid = 0; pid < NUM_PLAYERS && pid < kMaxPlayers; pid++) {
        if (ranks[pid] != kNoRank) {
            gPlayerPositionLUT[ranks[pid]] = (s16) pid;
        }
    }
    if (!net.IsSoloTest()) {
        RankDiag(net);
    }
}

// Temporary: owner is LAN-testing the v11 rank pipeline, so every 2 s dump what
// this machine ranks each kart as, from its own engine and from the host's
// stamps (the host records its own stamps as it emits them, so the two columns
// are its engine view vs what it published). If a screen still disagrees with
// the host this says which value is the odd one out.
void NetPuppet::RankDiag(NetSession& net) {
    static uint64_t sLast = 0;
    const uint64_t now = (uint64_t) std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();
    // 500 ms: a 2 s sampler proved too coarse for the "both screens show my guy
    // first" report. The host/client rank lines AGREED at every 2 s sample, so any
    // disagreement window lives BETWEEN samples - during side-by-side racing the
    // stamps can flip several times per second and a 2 s log cannot show it.
    if (now - sLast < 500) {
        return;
    }
    sLast = now;
    const uint8_t localSlot = net.LocalSlot();
    char line[320];
    // unstamped = bit set for a row THIS machine still has no host rank for.
    int n = snprintf(line, sizeof(line), "[RankDiag] %s unstamped=0x%02X engine[",
                     net.GetRole() == Role::Host ? "host" : "client", (unsigned) mStampMask);
    for (s32 pid = 0; pid < NUM_PLAYERS && n < (int) sizeof(line) - 8; pid++) {
        if (!(gPlayers[pid].type & PLAYER_EXISTS)) {
            continue;
        }
        n += snprintf(line + n, sizeof(line) - n, "%s%d", n > 24 ? " " : "", (int) gPlayers[pid].currentRank);
    }
    n += snprintf(line + n, sizeof(line) - n, "] stamped[");
    for (s32 pid = 0; pid < NUM_PLAYERS && n < (int) sizeof(line) - 8; pid++) {
        if (!(gPlayers[pid].type & PLAYER_EXISTS)) {
            continue;
        }
        const uint8_t slot = (uint8_t) (pid == 0 ? localSlot : (pid <= (int) localSlot ? pid - 1 : pid));
        const uint8_t r = net.RankOfSlot(slot);
        n += snprintf(line + n, sizeof(line) - n, "%s%s", n > 34 ? " " : "",
                      r == kNoRank ? "-" : std::to_string(r).c_str());
    }
    snprintf(line + n, sizeof(line) - n, "]");
    SPDLOG_INFO("{}", line);
}

// Pause ownership sits with the host. Detect its own gIsGamePaused transitions
// and tell everyone; guests apply whatever the host sent and never react to
// their own START button (guarded in race_logic.c / menu_items.c).
void NetPuppet::SyncPause(NetSession& net) {
    const bool paused = gIsGamePaused != 0;
    if (net.GetRole() == Role::Host) {
        if (paused != mHostPaused) {
            mHostPaused = paused;
            net.BroadcastPause(paused);
        }
        return;
    }
    bool hostPaused = false;
    if (!net.ConsumeHostPause(hostPaused) || hostPaused == paused) {
        return;
    }
    if (hostPaused) {
        // Mirror the host's pause trigger sequence, but without a controller
        // index: the pause menu needs a value, so point it at the local human.
        func_8028DF00();
        gIsGamePaused = 1;
        gPauseTriggered = 1;
        func_800C9F90(1);
    } else {
        gIsGamePaused = 0;
        func_8028DF38();
        func_800C9F90(0);
    }
}

void NetPuppet::OnRaceStart(NetSession& net) {
    mRacing = true;
    // New race, new bu \
    // bump windows: a pair table and a tick counter from the previous race would
    // otherwise silence the first real contact of this one.
    sBumpInit = false;
    sHitInit = false;
    sPuppetMask = 0;
    mPendingHandoff = false;
    // Drop any edges banked while this machine was in menus or on the previous
    // race's finish line. The accumulator is a singleton that runs from
    // read_controllers regardless of session state, and the first Input packet of
    // a race would otherwise deliver a stale Z press - which the host would read
    // as an item use the instant the lights go green.
    {
        uint16_t discard = 0;
        sLocalEdges.Take(discard, discard, discard);
    }
    // A race was armed, but this machine may still be standing in the previous
    // race's scene: nothing counts as finished until the new scene's countdown has
    // run and its karts have been spawned on the grid.
    mFinishSeen = 0;
    mRaceArmed = false;
    memset(mLapCompletionCs, 0, sizeof(mLapCompletionCs));
    memset(mLastLapCount, 0, sizeof(mLastLapCount));
    // v25 net Battle: fresh field, fresh battle-end tracking.
    mBattlePartsKnown = false;
    mBattleDone = false;
    mBattleElimCount = 0;
    memset(mBattleGhostTransition, 0, sizeof(mBattleGhostTransition));
    memset(mBattlePart, 0, sizeof(mBattlePart));
    memset(mBattleElimDone, 0, sizeof(mBattleElimDone));
    memset(mBattleElimOrder, 0, sizeof(mBattleElimOrder));
    memset(sBattleAliveCentiseconds, 0, sizeof(sBattleAliveCentiseconds));
    net.SetResultProvider([this](ResultPayload& out) { ProvideRaceResult(out); });
    // A mid-race joiner receives Welcome+Start+Handoff in one batch: grab the
    // briefing now so the character table below and the spawn both place us as
    // the kart we take over. (Welcome/Start/Handoff are processed by the
    // session Tick that runs before this one in the same frame.)
    if (net.ConsumeHandoff(mHandoff)) {
        mPendingHandoff = true;
    }
    mItemPrevState.clear();
    memset(mPlayerOfSlot, -1, sizeof(mPlayerOfSlot));
    memset(mHasTarget, 0, sizeof(mHasTarget));
    memset(mHasPrevTarget, 0, sizeof(mHasPrevTarget));
    memset(mPrevFlags, 0, sizeof(mPrevFlags));
    memset(mPrevFlags2, 0, sizeof(mPrevFlags2));
    memset(mSlotKnownItem, 0, sizeof(mSlotKnownItem));
    // Fresh field, fresh occupancy history: driver-left detection restarts.
    memset(mAdoptCountdown, 0, sizeof(mAdoptCountdown));
    memset(mSlotWasUsed, 0, sizeof(mSlotWasUsed));

    // Serialize the local kart (always gPlayers[0]) at the session's snapshot rate.
    net.SetStateProvider([this]() {
        // slot = kNoSlot sentinel. Two cases: our kart does not exist yet (the
        // mid-race joiner's track is still loading), or a takeover is armed but
        // we have not taken the spot yet - broadcasting the transient grid-tile
        // position then would puppet us onto the start line AND make the host
        // stop driving the CPU kart we still need its live pose from. Once we
        // have placed onto it (mHandoffPlaced), broadcast our real position so
        // peers puppet the kart we actually drive and the host releases it.
        if (!(gPlayers[0].type & PLAYER_EXISTS) || (mPendingHandoff && !mHandoffPlaced)) {
            StatePayload none{};
            none.slot = kNoSlot;
            return none;
        }
        return SnapshotKart(&gPlayers[0]);
    });

    // Client-server Phase 0: our raw pad state, sent to the host at State's cadence
    // and logged there only. Fields are read straight from gControllers[0] - the pad
    // the sim itself drives our kart from - so what the host sees is exactly what
    // this machine's physics consumed this tick. The lambda-local counter needs no
    // reset: NetPuppet is a singleton and seq only has to be monotonic per client
    // for the host's gap check (the host restarts its per-slot bookkeeping at 0, so
    // its first packet after any (re)connect never reads as a gap).
    net.SetInputProvider([]() {
        static uint32_t sSeq = 0;
        const struct Controller& pad = gControllers[0];
        InputPayload in{};
        in.slot = 0; // the session overwrites with the real local slot
        in.rawStickX = (uint16_t) pad.rawStickX;
        in.rawStickY = (uint16_t) pad.rawStickY;
        in.button = pad.button; // held bits are a level: sample as of now
        in.stickDirection = pad.stickDirection;
        // EDGES come from the per-frame accumulator instead of the pad. This packet
        // leaves on the State send cadence while the sim advances per logic tick, and
        // an instantaneous read of buttonPressed discards every
        // press that begins and ends between two sends. Item use is edge-only
        // (check_player_use_item tests buttonPressed & Z_TRIG and then clears it), so
        // those lost presses are lost ITEMS: the host fires fewer shells than the
        // player saw, which is the observed host-0-client-1 shell split.
        sLocalEdges.Take(in.buttonPressed, in.buttonDepressed, in.stickPressed);
        in.seq = sSeq++;
        return in;
    });

    // v11: the host's rank for the kart riding lobby slot `slot` (its own
    // kart's, a filler's, or a puppeted guest's - the host simulates or
    // receives all of them, so its currentRank is the only field-wide truth).
    // NetSession stamps it into every outgoing State packet; clients render the
    // HUD from the stamps because a client's own sort keys on finish-line
    // history it does not have for karts that are puppets on its machine.
    net.SetRankProvider([&net](uint8_t slot) -> uint8_t {
        // SlotToPlayerId maps the local slot to playerId 0 by design; remote
        // slot s lives at playerId s or s+1 depending on the local slot.
        const int8_t pid = NetPuppet::SlotToPlayerId(slot, net.LocalSlot());
        if (pid < 0 || pid >= NUM_PLAYERS || !(gPlayers[pid].type & PLAYER_EXISTS)) {
            return kNoRank;
        }
        // v12: publish the PROGRESS rank (laps + fraction), never the engine's
        // timestamp-based currentRank - that one ranks a stalled kart first.
        // Computed here rather than read from currentRank so the stamps do not
        // depend on SyncRanks having run earlier in the frame.
        uint8_t ranks[kMaxPlayers];
        NetPuppet::ComputeProgressRanks(ranks);
        return ranks[pid];
    });

    // Host only: the grid karts nobody in the lobby drives keep running as AI
    // here and are broadcast so every guest puppets the same traffic. Without
    // this each machine runs its own AI and the field visibly diverges. Tagged
    // with the (unoccupied) lobby slot whose spawn tile the kart sits on, which
    // maps to the same playerId on every machine.
    net.SetFillerProvider([&net](std::vector<StatePayload>& out) {
        const uint8_t localSlot = net.LocalSlot();
        // Client-server Phase 2: an authoritative host broadcasts its ENTIRE field,
        // not just the AI filler rows - every guest kart is simulated here (driven
        // from that guest's input) and its pose is the one every machine must draw.
        // So the occupancy skip that puppet mode needs (a guest streams itself) is
        // simply not applied. Our own kart is not in this loop: it rides the normal
        // per-frame State emit as always.
        const bool broadcastAll = net.GetRole() == Role::Host && net.ClientServerRace();
        for (uint8_t i = 1; i < kMaxPlayers; i++) {
            const uint8_t row = i <= localSlot ? i - 1 : i;
            // A slot taken over mid-race counts as occupied immediately, but
            // this kart must keep broadcasting until the newcomer's own first
            // snapshot lands - otherwise its puppet freezes on every screen
            // for the whole duration of the joiner's track load.
            if (!broadcastAll && net.Slot(row).used &&
                !(net.MidRaceAdmitted(row) && net.LastStateMs(row) == 0)) {
                continue;
            }
            Player* pl = &gPlayers[i];
            if (!(pl->type & PLAYER_EXISTS)) {
                continue;
            }
            StatePayload p = SnapshotKart(pl);
            p.slot = row;
            out.push_back(p);
        }
    });

    // Mid-race join (v9), host side: hand one of our live AI karts to the
    // newcomer. Reject (slot stays kNoSlot) when that row has no kart, and
    // take the held item's actor out of the world here - the joiner re-grants
    // it into its own window, and leaving our actor behind would leave a twin
    // orbiting a kart we no longer drive.
    net.SetHandoffProvider([&net, this](uint8_t wantSlot) {
        HandoffPayload h{};
        h.slot = kNoSlot;
        const uint8_t localSlot = net.LocalSlot();
        if (wantSlot == localSlot || wantSlot >= kMaxPlayers) {
            return h;
        }
        const int pid = wantSlot < localSlot ? wantSlot + 1 : (int) wantSlot;
        if (pid < 0 || pid >= NUM_PLAYERS) {
            return h;
        }
        Player* pl = &gPlayers[pid];
        if (!(pl->type & PLAYER_EXISTS)) {
            return h; // no filler kart on that row: nothing to hand over
        }
        // v25 net Battle: an eliminated kart (0 balloons) or a ghost bomb must
        // never be handed over - the spectator would take over a dead kart.
        if (net.IsBattleMode() &&
            (gPlayerBalloonCount[pid] < 0 || (pl->type & (PLAYER_UNKNOWN_0x40 | PLAYER_CINEMATIC_MODE)) != 0)) {
            return h;
        }
        h.slot = wantSlot;
        h.character = (uint8_t) pl->characterId;
        h.balloons = (int8_t) gPlayerBalloonCount[pid]; // v25 Battle: balloon seed
        h.lap = (uint8_t) (pl->lapCount < 0 ? 0 : pl->lapCount);
        h.windowItem = (uint8_t) (pl->currentItemCopy & 0xFF);
        h.pathIndex = (uint8_t) gPathIndexByPlayerId[pid];
        h.nearestPoint = gNearestPathPointByPlayerId[pid];
        h.angY = (int16_t) pl->rotation[1];
        h.x = ToFix16(pl->pos[0]);
        h.y = ToFix16(pl->pos[1]);
        h.z = ToFix16(pl->pos[2]);
        h.speed = ToFix16(pl->speed);
        if (h.windowItem != 0) {
            // Move the held item, don't delete it: wipe our window AND held
            // actor (same reset the Boo theft performs). Leaving the window
            // filled would let the stand-in AI re-throw the item during the
            // seconds before the takeover, duplicating it. The joiner
            // re-grants it into its own window at countdown end.
            ClearLocalItem(pid, h.windowItem);
            // Peers hold a replica of this filler's item (the Equip watcher
            // covers host AI too); ClearLocalItem alone would leave it
            // orbiting the puppet after the joiner's re-grant duplicates it.
            EventPayload stow{};
            stow.type = (uint8_t) ItemEvent::Stow;
            stow.slot = wantSlot;
            stow.itemId = h.windowItem;
            stow.targetSlot = kNoSlot;
            net.BroadcastItemEvent(stow);
        }
        return h;
    });

    // v10: the host answers "can a spectator take the kart on this grid row?"
    // by looking at its own field. Same row->playerId mapping as the handoff
    // provider, and the same existence test - but PURE: no item stripping, no
    // broadcasts, because this runs every Lobby heartbeat.
    net.SetTakeableProbe([&net](uint8_t wantSlot, uint8_t& outChar) {
        const uint8_t localSlot = net.LocalSlot();
        if (wantSlot == localSlot || wantSlot >= kMaxPlayers) {
            return false;
        }
        const int pid = wantSlot < localSlot ? wantSlot + 1 : (int) wantSlot;
        if (pid < 0 || pid >= NUM_PLAYERS) {
            return false;
        }
        Player* pl = &gPlayers[pid];
        if (!(pl->type & PLAYER_EXISTS)) {
            return false; // free row, but no kart standing on it
        }
        // v25 net Battle: dead karts (no balloons left) and ghost bombs are not
        // takeable; the spectator list must not offer them.
        if (net.IsBattleMode() &&
            (gPlayerBalloonCount[pid] < 0 || (pl->type & (PLAYER_UNKNOWN_0x40 | PLAYER_CINEMATIC_MODE)) != 0)) {
            return false;
        }
        outChar = (uint8_t) pl->characterId;
        return true;
    });

    // Resolve the authoritative track and select it in the browser.
    const std::string* track = nullptr;
    static std::string trackName;
    trackName.clear();
    for (const TrackInfo* info : gTrackRegistry.GetAllInfo()) {
        if (info && Fnv1a(info->ResourceName.c_str()) == net.RaceTrackHash()) {
            trackName = info->ResourceName;
            track = &trackName;
            break;
        }
    }
    if (track != nullptr) {
        TrackBrowser::Instance->SetTrack(*track);
    } else if (net.RaceTrackHash() != 0) {
        SPDLOG_WARN("[NetPuppet] Track hash {} not in local registry; racing current track",
                    net.RaceTrackHash());
    }
    // hash 0 => host kept whatever track is already loaded; no scene change.

    // Drive the grid from the lobby roster. Grid index == playerId: index 0 is
    // the local human, remote slot s lives at playerId PlayerIdForSlot(s), so
    // playerId i (i > 0) maps back to slot (i <= localSlot ? i - 1 : i). Both
    // machines derive the same table from the same roster, which keeps each
    // remote puppet's model consistent with its driver's pick. Unoccupied grid
    // positions get distinct unclaimed characters.
    // Occupancy for the character table is the race-START mask (v9), with the
    // live roster as fallback (solo test never receives a Start). A machine
    // whose scene loads after a mid-race join must reproduce the exact table
    // every other machine froze at Start; its own slot was still a free row
    // then, and gets the same spare character - which is precisely the one
    // the Handoff says the taken-over kart wears.
    uint8_t usedMask = net.StartMask();
    if (usedMask == 0) {
        for (uint8_t s = 0; s < kMaxPlayers; s++) {
            if (net.Slot(s).used) {
                usedMask |= (uint8_t) (1u << s);
            }
        }
    }
    uint32_t claimed = 0;
    for (uint8_t s = 0; s < kMaxPlayers; s++) {
        if (usedMask & (uint8_t) (1u << s)) {
            claimed |= 1u << (net.Slot(s).character & 7);
        }
    }
    // Walk free rows in ascending order and hand out spares in char order:
    // every machine derives the identical row->spare table (the older
    // playerId-order walk only agreed because the walker's own row was always
    // occupied; a mid-race joiner's own row was FREE at race start and would
    // shift every spare behind it out of sync with the other machines).
    const uint8_t localSlot = net.LocalSlot();
    uint8_t spare = 0;
    for (uint8_t row = 0; row < kMaxPlayers; row++) {
        const int8_t pid = PlayerIdForSlot(row, localSlot);
        if (usedMask & (uint8_t) (1u << row)) {
            gCharacterSelections[pid] = (s8) net.Slot(row).character;
            continue;
        }
        while (spare < kNumCharacters && (claimed & (1u << spare))) {
            spare++;
        }
        const uint8_t c = spare < kNumCharacters ? spare : (uint8_t) (row % kNumCharacters);
        claimed |= 1u << c;
        gCharacterSelections[pid] = (s8) c;
    }
    if (mPendingHandoff) {
        // The spare the joiner's table computes for its own row can differ from
        // the one the host gave the filler kart it takes over (the walk is
        // per-machine grid order). Wear the taken-over kart's character so this
        // screen agrees with every other screen about who is where.
        gCharacterSelections[0] = (s8) mHandoff.character;
    }

    // Two scene-change mechanisms, picked by the current gamestate:
    //  - already RACING (editor play mode / net race on another track):
    //    hot-swap via the transition race_logic_loop consumes (same as the
    //    editor's play toggle in ui/Tools.cpp). Loading a track underneath a
    //    live race instead crashes update_path_index on stale path counts.
    //  - any menu state: plain gamestate switch, like the engine's debug
    //    scene jump in menu_items.c; race_logic_loop never runs there.
    // v25 net Battle: the host's gameMode (adopted on Start/HandleLobby) picks
    // the engine mode the scene builds under. Battle gets gModeSelection = BATTLE
    // so vanilla supplies balloons, pop rules, the mk:battle item table and the
    // ghost-bomb lifecycle; Versus and Grand Prix stay VERSUS.
    // gPlaceItemBoxes is already 1 from the menu path but pin it so a prior
    // Time Trial (which zeroes it) can never leave a Battle arena item-box-less.
    const bool battleMode = net.IsBattleMode();
    gModeSelection = battleMode ? BATTLE : VERSUS;
    gCCSelection = CC_150;
    gScreenModeSelection = SCREEN_MODE_1P;
    gPlayerCount = gPlayerCountSelection1 = 1;
    gPlaceItemBoxes = 1;
    if (NetBattleDebugEnabled()) {
        char line[160];
        snprintf(line, sizeof(line), "OnRaceStart battle=%d engineMode=%d screen=%d cc=%d startSeq=%u",
                 battleMode ? 1 : 0, (int) gModeSelection, (int) gScreenModeSelection, (int) gCCSelection,
                 (unsigned) net.StartSeq());
        NetBattleLog(line);
    }
    gCurrentCourseId = (s16) TrackBrowser_GetTrackIndex();
    gFadeModeSelection = 1;
    // Kill the attract demo: RACE_STAGING calls start_race() every frame while
    // gDemoMode is set (race_logic.c), so a machine that still runs the menu
    // demo releases its grid instantly and the AI drives off while the other
    // waits behind Lakitu's lights. Same clear the single-player menu start
    // does (menu_items.c).
    gDemoMode = DEMO_MODE_INACTIVE;
    gDemoUseController = 0;
    if (gGamestate == RACING) {
        gGotoMode = RACING;
        gIsInQuitToMenuTransition = 1;
        gQuitToMenuTransitionCounter = 5;
    } else {
        gGamestateNext = RACING; // update_gamestate() -> setup_race() next frame
    }

    if (net.IsSoloTest()) {
        // Ghost orbits the local kart at ~1 rad/s so the puppet lerp/snap path
        // gets exercised without a second client. Engine yaw convention:
        // forward = (sin(-angY), cos(-angY)); orbit tangent => yaw = phase.
        static float sPhase = 0.0f;
        sPhase = 0.0f;
        net.SetGhostProvider([]() {
            sPhase += 0.033f; // ~1 rad/s at the 30 Hz emit rate
            Player* pl = &gPlayers[0];
            constexpr float kRadius = 300.0f;
            StatePayload p{};
            p.x = ToFix16(pl->pos[0] + cosf(sPhase) * kRadius);
            p.y = ToFix16(pl->pos[1]);
            p.z = ToFix16(pl->pos[2] + sinf(sPhase) * kRadius);
            p.angY = (int16_t) (uint16_t) (sPhase * (65536.0f / (2.0f * 3.14159265f)));
            p.speed = ToFix16(150.0f);
            p.lap = (uint8_t) (pl->lapCount < 0 ? 0 : pl->lapCount);
            return p;
        });
    }
}

// Mid-race join, guest side (v9): drive the CPU kart we were handed, starting
// NOW - no sitting through this machine's own countdown.
//
// The joiner's scene spawns our kart on its grid row and runs RACE_INIT ->
// SETUP -> STAGING -> Lakitu lights like any fresh race, and both RACE_INIT
// (race_logic.c:902) and setup_race() gate karts by setting
// PLAYER_START_SEQUENCE. A one-time placement was getting undone by that
// re-park - the field logs showed the kart parked back at the start line,
// flag E010, through the countdown. So instead of pinning every frame (which
// would just drag the kart along and ignore input), we re-take the spot only
// on the frames where the ENGINE currently has our kart gated, then clear the
// gates. PLAYER_STAGING routes a kart to the rev-in-place handler and
// PLAYER_START_SEQUENCE gates control-attach and the physics switch
// (player_controller.c:226/369); with both cleared the joiner is driving and
// steering immediately, even while his own lights still flip. On every other
// frame the engine has left our kart alone, so we leave the POSITION alone
// too - the player is away. start_race() only ever CLEARS START_SEQUENCE (a
// guarded XOR), so nothing re-gates us after we clear it once.
//
// Each gated-frame place uses the freshest pose the host has for that CPU kart
// (it drives it, tagged with our slot, until we start broadcasting our own).
// At this machine's green light we stop interfering, re-grant the held item
// into our window, and the takeover is over.
void NetPuppet::ApplyPendingHandoff(NetSession& net) {
    if (!mPendingHandoff) {
        HandoffPayload h{};
        if (!net.ConsumeHandoff(h)) {
            return;
        }
        mHandoff = h;
        mPendingHandoff = true;
        mHandoffPlaced = false;
        mHandoffWasGated = false;
        mHandoffSawPreRace = false;
        mHandoffReleased = false;
    }
    if (mHandoffReleased) {
        return;
    }
    Player* pl = &gPlayers[0];
    if (!(pl->type & PLAYER_EXISTS)) {
        return; // joiner's track is still loading; the grid kart does not exist yet
    }

    // Freshest pose of the kart we take over, if the host sent one this frame
    // (it drives that kart until our first real snapshot lands).
    RemoteState fresher{};
    if (net.ConsumeRemoteState(net.LocalSlot(), fresher)) {
        const StatePayload& s = fresher.snap;
        mHandoff.x = s.x;
        mHandoff.y = s.y;
        mHandoff.z = s.z;
        mHandoff.angY = s.angY;
        mHandoff.speed = s.speed;
        mHandoff.lap = s.lap;
        mHandoff.pathIndex = s.pathIndex;
        mHandoff.windowItem = s.windowItem; // the host may have rolled a new item
        mHandoff.balloons = s.balloons;     // v25 Battle: balloon count follows the kart
    }

    // Place on the RISING EDGE of the engine's gate: the frame the scene
    // spawns our kart gated, and every frame it re-parks it (the setup_race
    // re-park that undid the one-shot - E010 sustained in the field logs).
    // While the gate stays up we leave the kart alone, so the player actually
    // drives during the countdown; if the gate never comes back up we still
    // place once, so a kart that spawned ungated (bare PLAYER_EXISTS) takes
    // the spot instead of sitting on its grid tile forever.
    const bool gated = (pl->type & (PLAYER_START_SEQUENCE | PLAYER_STAGING)) != 0;
    const bool takeSpot = (gated && !mHandoffWasGated) || !mHandoffPlaced;
    mHandoffWasGated = gated;
    if (takeSpot) {
        pl->pos[0] = FromFix16(mHandoff.x);
        pl->pos[1] = FromFix16(mHandoff.y);
        pl->pos[2] = FromFix16(mHandoff.z);
        // oldPos = pos so the teleport is not read as a giant frame delta
        // (which the physics would integrate as spurious velocity); the kart's
        // momentum comes from the speed fields instead.
        pl->oldPos[0] = pl->pos[0];
        pl->oldPos[1] = pl->pos[1];
        pl->oldPos[2] = pl->pos[2];
        pl->rotation[1] = mHandoff.angY;
        pl->speed = FromFix16(mHandoff.speed);
        pl->currentSpeed = pl->speed;
        pl->lapCount = mHandoff.lap;
        gNearestPathPointByPlayerId[0] = mHandoff.nearestPoint;
        gPathIndexByPlayerId[0] = mHandoff.pathIndex;
        // The kart's lap BOOKKEEPING must teleport with the kart, not just its
        // pose. update_player_path_completion (code_80005FD0.c) counts a crossing
        // PURELY positionally: playerZ crosses gPathStartZ relative to
        // gPreviousPlayerZ[pid]. Placing a kart mid-track while those two still
        // describe the grid tile therefore fabricates a lap the kart never drove,
        // and on the final lap a fabricated lap reads as finishing - which is what
        // fired the GP closing timer the instant a joiner took over. Seeding
        // gLapCountByPlayerId with the laps actually covered also re-couples it to
        // lapCount, so the engine's own sync (race_logic.c func_8028EF28) stops
        // dragging lapCount down toward a fresh 0.
        gLapCountByPlayerId[0] = (s32) mHandoff.lap;
        gPreviousPlayerZ[0] = pl->pos[2];
        // v25 net Battle: the taken-over kart's balloons teleport with it. The
        // joiner's fresh kart spawned with 3 balloons; reseat the count and the
        // present/gone balloon statuses so this machine's battle state matches
        // the kart it took over (only live karts with balloons >= 0 are handed
        // over - see the handoff provider). Departing statuses stay local; the
        // exact packed status follows on the owner's own snapshots once it emits.
        if (net.IsBattleMode()) {
            gPlayerBalloonCount[0] = (s16) mHandoff.balloons;
            for (int k = 0; k < 3; k++) {
                gPlayerBalloonStatus[0][k] = (k <= (int) mHandoff.balloons) ? BALLOON_STATUS_PRESENT : BALLOON_STATUS_GONE;
            }
            if (NetBattleDebugEnabled()) {
                char line[128];
                snprintf(line, sizeof(line), "handoff battle seed balloons=%d", (int) mHandoff.balloons);
                NetBattleLog(line);
            }
        }
        mHandoffPlaced = true;
    }

    // Release only once THIS scene has run its own pre-green phase and reached
    // the green light with the spot taken. The sawPreRace guard matters when
    // this machine is still sitting in a leftover race scene (gRaceState==3
    // from a previous race): releasing there would strand the joiner on the
    // grid after setup_race re-spawns, because we stop touching the kart once
    // released. Forcing one pre-green pass first guarantees we re-take the
    // fresh scene's respawned grid kart before releasing.
    if (gRaceState < RACE_IN_PROGRESS) {
        mHandoffSawPreRace = true;
    }
    if (gRaceState >= RACE_IN_PROGRESS && mHandoffPlaced && mHandoffSawPreRace) {
        if (mHandoff.windowItem != 0 && pl->currentItemCopy != (s16) mHandoff.windowItem) {
            func_8007ABFC(0, (s32) mHandoff.windowItem);
        }
        mHandoffReleased = true;
        mPendingHandoff = false;
        return;
    }

    // Clear the gates EVERY pre-green frame. Those two bits only block input
    // attach and normal physics; nothing else reads them per frame. Because we
    // re-clear every frame, any engine re-arm (spawn, setup_race re-park, the
    // one-shot RACE_INIT arm) is seen as a fresh rising edge next frame and
    // re-takes the spot; between re-arms the joiner drives with full input
    // while his own lights are still flipping.
    // ponytail: if some future engine path re-armed the gate every frame AND
    // re-parked the kart every frame, this would pin the joiner on the grid;
    // no such path exists today (only the podium scene re-arms repeatedly, and
    // it is never reached by a net race).
    pl->type = (uint16_t) (pl->type & ~(PLAYER_START_SEQUENCE | PLAYER_STAGING));
}

// (ReconcileSelfKart REMOVED in rig run 3, and deliberately not replaced with a
// gentler variant. The Phase 2 "leash" assumed the client's world stays close to
// the host's so drift would stay inside the dead-zone. It does not: item boxes roll
// from each machine's own RNG from the first box onward, hit resolution is
// per-machine, and every divergence moves a pose. Once drift crossed the dead-zone
// the leash dragged a FULLY LOCAL-SIMULATED kart toward a pose from a different
// world - through the client's own geometry, where the local sim pinned it ("gets
// stuck after a while"), and into its own hazards ("random damage"). A half puppet
// is worse than either extreme. Until real client-side prediction with rollback
// exists (plan Phase 4), the client's own kart is authoritative for its own screen
// and NOTHING moves it from the outside.)
void NetPuppet::UpdatePuppets(NetSession& net) {
    const uint8_t localSlot = net.LocalSlot();
    constexpr uint32_t kTumbleEffects = HIT_EFFECT | 0x400 | HIT_BY_ITEM_EFFECT | UNKNOWN_EFFECT_0x1000000;
    // Client-server Phase 1/2: on an authoritative host every occupied guest row
    // is driven from that guest's pad (NetApplyRemotePads) and its pose broadcast
    // from here, so the puppet layer must not claim it. Read once for the loop -
    // and from the FROZEN per-race flag, matching what NetApplyRemotePads does.
    const bool csHostOwnsGuests = net.GetRole() == Role::Host && net.ClientServerRace();

    // Full host authority (Phase 2b): on a client-server CLIENT our OWN kart is
    // simulated by the host as well, so this layer must drive it from the wire like
    // every other kart. That is what makes it ONE simulation per kart - the only
    // arrangement that cannot desync, and the reason the two-authoritative-copies
    // hybrid was unplayable. Consequences, all intended: the kart is stripped of
    // PLAYER_HUMAN/PLAYER_CPU (no local physics, no item-box or hazard collision,
    // no local item firing - the host does all of that from our forwarded pad), the
    // camera keeps following it because the view is bound to playerId 0 by INDEX
    // (skybox_and_splitscreen.c:738, camera.c:347), and the two human-gated engine
    // paths that must still treat it as "the local player" ask NetCsClientOwnKart.
    // The one exception is a mid-race handoff, which owns our kart locally until this
    // machine's green light (see ApplyPendingHandoff).
    const bool ownKartIsPuppet = net.GetRole() == Role::Client && net.ClientServerRace();
    const bool puppetOwnSlot = ownKartIsPuppet && !mPendingHandoff;

    // The client-server CLIENT's OWN kart is a puppet too, but a materially different
    // one from a remote puppet: it resolves NO collisions on this machine (the overlap
    // test func_802903D8 returns early when neither kart is local, and a CS own-kart is
    // always flagged puppet), and it is exempt from local box/hazard collision, so there
    // is no local simulation for a tight follow to fight. That makes the loose
    // kFollowAlpha unnecessary here, and it is why tightening it does NOT reopen the
    // "half-puppet fights the local world" failure that forced the leash to be deleted
    // (plans/client-server-plan.md, run 3): the leash applied an EXTERNAL correction on
    // TOP of live local physics; a CS own-kart has no local physics to correct.
    //
    // It was added for the owner's CS-feel complaint ("delayed, no jumping, stuck into
    // the ground, drifting delayed, cart animation delayed"). HONEST RESULT, measured
    // after the fact (plans/client-server-plan.md run 11b): it does remove our own
    // smoothing - the own kart's pose error against the host's sim drops from ~5 units
    // to ~1 (median) - but the owner's verdict at the tightest setting was still "it
    // just doesn't feel like Mario Kart". So this knob fixes pose error, NOT the feel,
    // and the feel gap is the missing LOCAL MOVEMENT INTEGRATOR (a CS client runs none
    // for its own kart), which no follow constant can supply. Do not describe this as a
    // feel fix; it is a pose-accuracy knob and a diagnostic ("is it us or the wire").
    // Remote puppets and classic mode are unaffected by this particular knob: a classic
    // own-kart is never a puppet, so this path never touches it.
    // FIXED at 60% (the shipped, measured default): client-server own-kart follow
    // is a pose-accuracy calibration, not a user option. No per-machine difference
    // is allowed to change the puppet trajectory, so this is a constant now.
    constexpr float ownFollowAlpha = 0.60f;
    // The same knob for REMOTE karts, i.e. the classic-mode other-kart pose. Measured
    // reason (netcode-architecture.md 3c + run 11b): a kart following at kFollowAlpha
    // sits ~5-7 units behind its owner's true pose, while the kart-vs-kart contact test
    // fires at 6.0 units, so the two machines disagree about a bump roughly half the
    // time - the "I hit him / he didn't" report, with ~4-6 of those units self-inflicted
    // by this constant rather than paid to the network. Default 25 % == kFollowAlpha
    // exactly, so nothing changes until someone asks. Sweep in modest steps: height
    // shares this constant and 0.8 vertical is what produced "the kart floats down into
    // the ground", because pos[1] is a raw stale surface altitude, not a smoothed one.
    // Default 75, measured rather than tuned by feel: an exponentially followed moving
    // target settles (1/alpha - 1) follow-steps behind it, so 25 % parked every remote
    // kart 3 steps - about 5 units, a whole contact band - behind its owner, almost all
    // of it along the direction of travel (plans/client-server-plan.md Run 13: 2 of 38
    // contacts agreed between machines). 75 % settles at 0.33 steps, under a unit.
    // Keep this default in step with the PortMenu widget's DefaultValue.
    // FIXED at 75% (the shipped, measured default): remote puppet follow is part
    // of the netcode contract, not a per-machine slider. The A/B tuning phase is
    // over; a live value difference here changed the picture on one screen only.
    constexpr float remoteFollowAlpha = 0.75f;

    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        const auto& info = net.Slot(slot);
        if (slot == localSlot && !puppetOwnSlot) {
            continue;
        }
        // Tighter follow for THIS client's own puppet kart than for remote ones; both
        // tunable, remote defaults to the historical constant.
        const float followAlpha = (slot == localSlot && puppetOwnSlot) ? ownFollowAlpha : remoteFollowAlpha;
        // P4: the driver of a puppeted kart went away mid-race. Arm on the
        // slot's used->unused flip (the session's PeerDisconnected clears the
        // slot the frame the socket dies), then a few frames later hand the
        // kart to the engine's own AI, so the field never keeps a frozen
        // obstacle you can bump into for the rest of the race. This mirrors
        // vanilla, where these karts are SPAWNED as PLAYER_CPU and this layer
        // strips that flag to steer them - taking it back is the hand-over.
        // The delay exists because the flip lands mid-frame while the hand-back
        // wants the puppet's live window/position.
        if (mSlotWasUsed[slot] && !info.used && mAdoptCountdown[slot] == 0) {
            mAdoptCountdown[slot] = kAdoptDelayFrames;
            // The departed driver's name no longer belongs to this kart; the
            // tag FOLLOWs the player, so it would keep floating over the AI kart.
            if (LiveTag(mNameTag[slot]) != nullptr) {
                mNameTag[slot]->bPendingDestroy = true; // GC reclaims it this frame
            }
            mNameTag[slot] = nullptr;
        }
        mSlotWasUsed[slot] = info.used;
        if (mAdoptCountdown[slot] != 0) {
            if (net.GetRole() != Role::Host) {
                mAdoptCountdown[slot] = 0; // only the owner machine hands over
            } else if (--mAdoptCountdown[slot] == 0) {
                if (HandLostKartToAI(PlayerIdForSlot(slot, localSlot), slot)) {
                    continue; // the engine drives it; the filler seamer broadcasts it
                }
                mAdoptCountdown[slot] = 10; // no kart spawned on that row yet: retry
            }
        }
        // Guests also puppet the host's AI filler karts for unoccupied slots
        // (tagged with the slot whose spawn tile they sit on); the host keeps
        // driving those with its own AI. Same for a slot handed to a mid-race
        // joiner: the host's CPU stands in until that client's first snapshot
        // arrives, otherwise its kart would freeze for the whole track load.
        // On an experimental client-server host, every occupied guest row is driven
        // from the guest's pad (NetApplyRemotePads) the instant it has input, and
        // held as a CPU stand-in until then - so the puppet layer must never claim
        // it. Claiming would strip PLAYER_CPU (so the pad flip below would miss it)
        // and mirror the guest's own State over the host's authoritative sim.
        const bool csGuestRow = csHostOwnsGuests && info.used;
        const bool hostDrivesIt = net.GetRole() == Role::Host &&
                                  (!info.used || (net.MidRaceAdmitted(slot) && net.LastStateMs(slot) == 0) || csGuestRow);
        if (hostDrivesIt) {
            continue;
        }
        const int8_t pid = PlayerIdForSlot(slot, localSlot);
        Player* pl = &gPlayers[pid];

        // Take over (or re-take over after an engine respawn): clearing
        // PLAYER_CPU removes both the AI and the player physics, leaving an
        // inert kart we drive from snapshots only. CharacterId is left alone:
        // kart textures are bound at spawn time.
        if (pl->type & (PLAYER_CPU | PLAYER_HUMAN)) {
            pl->type = (uint16_t) (pl->type & ~(PLAYER_CPU | PLAYER_HUMAN));
            mPlayerOfSlot[slot] = pid;
        }
        if (pid >= 0 && pid < 32) {
            sPuppetMask |= 1u << pid;
        }
        if (!(pl->type & PLAYER_EXISTS)) {
            continue; // grid not spawned yet
        }

        RemoteState rs{};
        if (net.ConsumeRemoteState(slot, rs)) {
            // Remember the pose we were chasing before replacing it: the
            // interpolator's segment is prev->target.
            if (mHasTarget[slot]) {
                mPrevTargetPos[slot][0] = mTargetPos[slot][0];
                mPrevTargetPos[slot][1] = mTargetPos[slot][1];
                mPrevTargetPos[slot][2] = mTargetPos[slot][2];
                mHasPrevTarget[slot] = true;
                // The span the segment is traversed across, in REAL TIME. The wire
                // is paced by the SENDER's frame base (16 or 33 ms) while this
                // machine renders on its own, so on a 60 fps renderer the gap in
                // frames alternates 2, 1, 2, 1 even though the packets are evenly
                // spaced. B3 divided by that frame gap, so the buffer expired a
                // frame early whenever it was 1: hold, then jump - the owner's
                // 2026-12-02 "host still rubber bands on the client". Milliseconds
                // do not depend on either machine's frame rate, so they cannot.
                const uint64_t nowMs = NowMs();
                const int32_t sinceMs =
                        mArrivalMs[slot] != 0 ? (int32_t) (nowMs - mArrivalMs[slot]) : 0;
                // Latch the newest observed interval - it naturally follows the
                // sender's actual cadence.
                if (sinceMs > 0 && sinceMs <= 1000) {
                    mIntervalMs[slot] = sinceMs;
                }
                mArrivalMs[slot] = nowMs;
            }
            // A first-ever arrival has no previous: no segment, no span.
            else {
                mIntervalMs[slot] = 0;
                mArrivalMs[slot] = NowMs();
            }
            // B2: keep the raw arrival and the interval velocity that drives it
            // B2: remember the raw arrival (cap + probe reference).
            mRawPacketPos[slot][0] = FromFix16(rs.snap.x);
            mRawPacketPos[slot][1] = FromFix16(rs.snap.y);
            mRawPacketPos[slot][2] = FromFix16(rs.snap.z);
            mTargetPos[slot][0] = rs.snap.x;
            mTargetPos[slot][1] = rs.snap.y;
            mTargetPos[slot][2] = rs.snap.z;
            mTargetRot[slot] = (uint16_t) rs.snap.angY;
            mTargetSpeed[slot] = rs.snap.speed;
            mTargetLean[slot] = rs.snap.lean;
            mTargetSteer[slot] = rs.snap.steer;
            mTargetDriftState[slot] = rs.snap.driftState;
            mTargetDriftTimer[slot] = rs.snap.driftTimer;
            mTargetEngine[slot] = rs.snap.enginePitch;
            mHasTarget[slot] = true;
            // Lap counting for OUR own puppet stays LOCAL: gLapCountByPlayerId[0]
            // advances when the interpolated kart crosses the line (update_player
            // runs for every kart), and func_8028EF28 converges pl->lapCount from
            // that. Overwriting lapCount with the host's number would let the two
            // sources fight - the wire mirror usually wins the race because our
            // interpolated position LAGS the host's, the first branch would then
            // undo the local increment, and the client's own finish would only ever
            // reach the CPU park branch, so its race would never end. Keeping this
            // local is precisely classic netplay behaviour for the local kart.
            if (!(slot == localSlot && puppetOwnSlot)) {
                pl->lapCount = rs.snap.lap;
            }
            // Mirror of this kart's item window, authoritative every snapshot:
            // covers box rolls, hot-air-balloon grants, the host's CPU filler
            // (its snapshots arrive through the same seam) and steals, with no
            // bookkeeping of our own. Feeds the Boo steal's victim pool.
            const uint8_t prevKnownItem = mSlotKnownItem[slot];
            mSlotKnownItem[slot] = rs.snap.windowItem;
            // Full host authority: OUR own puppet kart. Its HUD item window must
            // show what the HOST rolled for us - the local window state machine
            // never advances, because a puppet is exempt from box collision, so
            // without this the icon would freeze at whatever it held at spawn.
            // func_8007ABFC re-inits the window object with the host's roll as an
            // override (the same call the mid-race handoff seam uses); on the
            // item->empty transition clear it the way a use would.
            if (slot == localSlot && puppetOwnSlot && rs.snap.windowItem != prevKnownItem) {
                if (rs.snap.windowItem != 0) {
                    func_8007ABFC(0, (s32) rs.snap.windowItem);
                } else {
                    ClearLocalItem(0, prevKnownItem);
                }
            }
            // Puppets skip player physics, so mirror only the tumble states the
            // render path reads. The owner's frame counter drives the tumble
            // texture; yaw spin still arrives via rotation[1] above.
            // ponytail: unk_042 (shadow roll) and angX/angZ are not mirrored;
            // the visible somersault is sprite-frame + yaw driven. If shadow
            // tilt ever matters, add an int16 roll field to StatePayload and
            // apply it here; angX/angZ are already on the wire but unused by
            // the kart render path.
            uint32_t remoteEffects = 0;
            if (rs.snap.flags & 4u) {
                remoteEffects |= HIT_EFFECT;
            }
            if (rs.snap.flags & 8u) {
                remoteEffects |= 0x400;
            }
            if (rs.snap.flags & 16u) {
                remoteEffects |= HIT_BY_ITEM_EFFECT;
            }
            if (rs.snap.battleEffect & kBattleEffectVerticalTumble) {
                remoteEffects |= UNKNOWN_EFFECT_0x1000000;
            }
            if ((rs.snap.flags & 16u) || (rs.snap.battleEffect & kBattleEffectVerticalTumble)) {
                pl->kartGraphics |= CRASH;
            } else {
                pl->kartGraphics &= ~CRASH;
            }
            // Thunderbolt: flash pulses while LIGHTNING_EFFECT && unk_0B0 < 0x78
            // (render path ticks that for us); the shrink is player->size, which
            // the owner animates and we follow straight from the snapshot.
            if (rs.snap.flags & 32u) {
                remoteEffects |= LIGHTNING_EFFECT;
                pl->unk_0B0 = rs.snap.lightning;
            }
            pl->size = (f32) rs.snap.size / 128.0f;
            if (rs.snap.flags & 64u) {
                remoteEffects |= 0x08000000; // squish-recovery tint
            }
            if (rs.snap.flags & 128u) {
                remoteEffects |= STAR_EFFECT; // shimmer/particles read the local timer
            }
            if (rs.snap.flags2 & 1u) {
                remoteEffects |= BOO_EFFECT; // invisible + intangible; fades are per-frame below
            }
            // Drift. Bit 0 of `flags` has carried the owner's DRIFTING_EFFECT since
            // v2 and nothing on this side ever read it, so every remote kart looked
            // like it was cornering on rails: no drift smoke, no drift sound, and no
            // camera drift-swing when it is OUR own puppet being driven by the host.
            // Safe to mirror because the two engine places that would fight it -
            // func_80036C5C (sets it from R/Z presses) and func_80036CB4 (clears it
            // when not PLAYER_HUMAN) - both sit inside the movement path that a
            // puppet skips, which is also why the bit never got cleared on its own.
            if (rs.snap.flags & 1u) {
                remoteEffects |= DRIFTING_EFFECT;
            }
            pl->effects = (pl->effects & ~(kTumbleEffects | LIGHTNING_EFFECT | 0x08000000u | STAR_EFFECT |
                                           (uint32_t) BOO_EFFECT | (uint32_t) DRIFTING_EFFECT)) |
                          remoteEffects;
            pl->unk_0A8 = (s16) rs.snap.tumbleFrame;
            // The squash/hop squash animation is driven by unk_DB4 fields that
            // only the owner's effect tick seeds. Mirror the rising edge of the
            // hit/recovery bits and seed the same values trigger_squish would, so
            // the render pass (which runs for every existing kart) animates it.
            const uint8_t curFlags = rs.snap.flags;
            const uint8_t prevFlags = mPrevFlags[slot];
            mPrevFlags[slot] = curFlags;
            if ((curFlags & 4u) && !(prevFlags & 4u)) {
                pl->unk_DB4.unk2 = 0;
                pl->unk_DB4.unk10 = 4.5f;
                pl->effects &= ~0x08000010;
                D_80165190[0][pid] = 1;
            }
            if ((curFlags & 64u) && !(prevFlags & 64u)) {
                pl->unk_DB4.unk2 = 0;
                pl->unk_DB4.unk10 = 3.0f;
                D_80165190[0][pid] = 1;
            }
            // Star: the shimmer/particle render reads gPlayerStarEffectStartTime
            // against the local course timer; seed it at our receive time so the
            // effect animates the same duration here. The snapshot owns the
            // start/end of the effect itself.
            if ((curFlags & 128u) && !(prevFlags & 128u)) {
                gPlayerStarEffectStartTime[pid] = (s32) gCourseTimer;
            }
            // Boo: the same timer trick drives the fade (apply_boo_effect reads
            // gPlayerBooEffectStartTime against gCourseTimer). Seed on the
            // rising edge; apply_boo_effect is then called every frame below so
            // the alpha ramps in, holds, and ramps out here too. Clear the
            // particle pool like trigger_boo's human branch does, so no drift
            // smoke lingers on the fading kart.
            const uint8_t prevF2 = mPrevFlags2[slot];
            if ((rs.snap.flags2 & 1u) && !(prevF2 & 1u)) {
                gPlayerBooEffectStartTime[pid] = (s32) gCourseTimer;
                for (s32 p = 0; p < 10; p++) {
                    pl->particlePool0[p].isAlive = 0;
                    pl->particlePool0[p].unk_01E = 0;
                    pl->particlePool0[p].type = 0;
                }
            }
            // v25 net Battle: mirror the owner-authored battle state for this
            // puppet. Balloons + packed departing statuses and the fade alpha are
            // copied verbatim. Ghost flags are applied as STATE (type bits +
            // bomb display), NOT triggers - the owner already ran the fade
            // machine and the elimination trigger, and re-running them on a
            // puppet would fight the mirrored alpha. Log only on transitions.
            if (net.IsBattleMode()) {
                u16 packed = 0;
                for (int k = 0; k < 3; k++) {
                    packed |= (u16) ((rs.snap.balloonStatus >> (2 * k)) & 3u) << (2 * k);
                }
                NetApplyRemoteBalloonState(pid, (s32) rs.snap.balloons, packed);
                pl->alpha = (s16) rs.snap.battleAlpha;
                const bool activeBomb = (rs.snap.flags2 & 4u) != 0;
                const bool roamingGhost = (rs.snap.flags2 & 0x80u) != 0;
                // Bugs 20/22: the roaming ghost is visible, but dimmer than an
                // active bomb/ordinary kart. Keep the owner fully visible locally;
                // peers get a lower alpha through this mirrored state.
                if (roamingGhost) {
                    pl->alpha = 0x30;
                }
                const bool elim = (rs.snap.flags2 & 64u) != 0;
                const bool invis = (rs.snap.flags2 & 32u) != 0;
                if (activeBomb) {
                    pl->type |= PLAYER_UNKNOWN_0x40;
                } else {
                    pl->type &= ~PLAYER_UNKNOWN_0x40;
                }
                if (roamingGhost) {
                    pl->type |= PLAYER_INVISIBLE_OR_BOMB;
                } else if (!activeBomb) {
                    pl->type &= ~PLAYER_INVISIBLE_OR_BOMB;
                }
                if (elim) {
                    pl->type |= PLAYER_CINEMATIC_MODE;
                } else {
                    pl->type &= ~PLAYER_CINEMATIC_MODE;
                }
                if (invis) {
                    pl->kartProps |= BECOME_INVISIBLE;
                } else {
                    pl->kartProps &= ~BECOME_INVISIBLE;
                }
                // Only an active bomb draws the bomb sprite. A harmless ghost
                // uses the translucent kart renderer and has no bomb display.
                CM_DisplayBattleBombKart(pid, activeBomb ? (s32) rs.snap.battleAlpha : 0);
                if (NetBattleDebugEnabled() && (prevF2 & (4u | 64u | 0x80u)) != (rs.snap.flags2 & (4u | 64u | 0x80u))) {
                    char line[192];
                    snprintf(line, sizeof(line),
                             "puppet battle flags pid=%d slot=%d activeBomb=%d roamingGhost=%d elim=%d alpha=%d balloons=%d",
                             (int) pid, (int) slot, activeBomb ? 1 : 0, roamingGhost ? 1 : 0, elim ? 1 : 0,
                             (int) rs.snap.battleAlpha, (int) rs.snap.balloons);
                    NetBattleLog(line);
                }
            }
            mPrevFlags2[slot] = rs.snap.flags2;
        }
        if (!mHasTarget[slot]) {
            continue; // never heard from this peer yet: leave it parked
        }

        // B3 (plans/classic-contact-plan.md): DETERMINISTIC BUFFER INTERPOLATION.
        // No velocity estimate, no extrapolation, no feedback - so the drawn kart
        // cannot pulse by construction.
        //
        // Three predictors were tried and each showed the owner a rubber band:
        // snapshot+lastDelta (8/16 quantization), delta/1 tick (2x), and delta/
        // measured gap (still a step at every arrival, just a smaller one). The
        // measured symptom was identical each time in `netplay_step_jitter.ps1`:
        // per-frame steps of 1, 1, 4, 1, 1, 4 at a constant 33 ms frame time, with
        // corr(step,dt) ~ 0 - a draw that pulses rather than tracking real time.
        //
        // Buffer interpolation removes the whole class of bug instead of tuning it:
        // render the peer one packet interval IN THE PAST, between the two most
        // recent arrivals, using their ARRIVAL times. The path is then a straight
        // line per interval as long as the interpolated packet rate keeps up, and
        // the cost is a constant, identical lag on every remote kart - the same for
        // both machines, so it does not create a fairness split the way a pulse
        // does. Nothing here reads pl->pos, so it cannot sawtooth.
        //
        // Residual (honest): a packet that ARRIVES late stretches one interval and
        // the interpolation slows for those frames. That is a bounded wobble of the
        // buffer, not a pulse.
        //
        f32 tx = mRawPacketPos[slot][0];
        f32 ty = mRawPacketPos[slot][1];
        f32 tz = mRawPacketPos[slot][2];
        if (mHasPrevTarget[slot]) {
            const f32 prevX = FromFix16(mPrevTargetPos[slot][0]);
            const f32 prevY = FromFix16(mPrevTargetPos[slot][1]);
            const f32 prevZ = FromFix16(mPrevTargetPos[slot][2]);
            // Snapshot interpolation, one interval of buffer, measured in REAL
            // TIME: at the moment the newest packet lands t = 0, so we draw the
            // OLDER sample (that lag IS the buffer) and walk to the newer one
            // over exactly one observed interval. The next arrival resets t to 0
            // on the sample we were just approaching, so the drawn path stays
            // continuous and early arrivals are harmless (they reset before the
            // clamp). Only a LATE packet can reach the clamp, and it just holds
            // the newest sample until the wire catches up.
            //
            // Milliseconds, not frames - that was the actual 2026-12-02 bug. The
            // packets are paced by the SENDER's frame base while this machine
            // renders on its own, so on a 60 fps renderer the arrival gap in
            // FRAMES alternates 2, 1, 2, 1 for evenly spaced 33 ms packets. B3
            // divided by the previous frame gap, so half the intervals used a
            // half-length span, expired the buffer in one frame, and produced the
            // owner's "host still rubber bands on the client": the client log's
            // drawn steps of 16, 0, 8, 7, 14, 0 - a freeze, then a jump.
            // Milliseconds are the wire's own unit and cannot alternate.
            //
            // Never extrapolate past the newest sample (B2's whole class of bug).
            const int32_t spanMs = mIntervalMs[slot];
            f32 t = 0.0f;
            if (spanMs > 0) {
                const f32 sinceMs = (f32) (NowMs() - mArrivalMs[slot]);
                t = fminf(1.0f, sinceMs / (f32) spanMs);
            }
            tx = prevX + (tx - prevX) * t;
            ty = prevY + (ty - prevY) * t;
            tz = prevZ + (tz - prevZ) * t;
        }
        const f32 dx = tx - pl->pos[0];
        const f32 dy = ty - pl->pos[1];
        const f32 dz = tz - pl->pos[2];
        const f32 dist = sqrtf(dx * dx + dy * dy + dz * dz);

        pl->oldPos[0] = pl->pos[0];
        pl->oldPos[1] = pl->pos[1];
        pl->oldPos[2] = pl->pos[2];
        const bool puppetTeleported = dist > kSnapDistance;
        if (puppetTeleported) {
            // Also drop the interpolation history: a respawn or takeover must not
            // be smeared across the old track.
            pl->pos[0] = tx;
            pl->pos[1] = ty;
            pl->pos[2] = tz;
            mHasPrevTarget[slot] = false;
        } else {
            // Speed-scaled follow: a faster kart closes on its target proportionally
            // faster so the per-frame error stays bounded at high CC (see
            // SpeedScaledFollowAlpha). At vanilla speed the scale is 1.0, so this is
            // byte-identical to the old fixed-fraction step.
            const float scaledAlpha = SpeedScaledFollowAlpha(followAlpha, FromFix16(mTargetSpeed[slot]));
            pl->pos[0] += dx * scaledAlpha;
            pl->pos[1] += dy * scaledAlpha;
            pl->pos[2] += dz * scaledAlpha;
        }
        // Per-frame velocity for kart-vs-kart contact only (unchanged contract:
        // NetKartVelocity, displacement-per-frame, never written into pl->velocity).
        // Remember how fast this puppet actually moved, for kart-vs-kart contact
        // only (see NetKartVelocity). The engine keeps velocity as
        // displacement-per-frame (`nextX = posX + velocity[0]`,
        // player_controller.c:1982) and the follow step above moves pos by exactly
        // that kind of amount once per push_frame, so the difference IS the
        // velocity in the engine's own units - no frame-rate divisor, and no
        // sins/coss heading convention to get wrong.
        //
        // It is deliberately NOT written into pl->velocity. Vanilla's movement
        // integrator has no PLAYER_CPU/HUMAN gate (func_80028864 dispatches on a
        // camera test, player_controller.c:337-351), so it still runs for a puppet
        // that is on screen; a nonzero pl->velocity there would be added to pos by
        // the integrator AND re-measured by us next frame, compounding without
        // bound. Zero velocity is what made that path inert until now.
        if (puppetTeleported) {
            // A respawn/handoff teleport must not read as a supersonic kart.
            mVelocityByPid[pid][0] = mVelocityByPid[pid][1] = mVelocityByPid[pid][2] = 0.0f;
        } else {
            mVelocityByPid[pid][0] = pl->pos[0] - pl->oldPos[0];
            mVelocityByPid[pid][1] = pl->pos[1] - pl->oldPos[1];
            mVelocityByPid[pid][2] = pl->pos[2] - pl->oldPos[2];
        }
        // Follow the owner's slide angle with the same easing as yaw. This single
        // field is what the renderer turns into kart attitude: body rotation
        // (render_player.c spC0 = -rotation[1] - unk_0C0) and the lean animation
        // frames. Nothing else writes it on this machine: a puppet runs no
        // movement integrator, and vanilla's own writer (func_8002AE38) sits
        // inside that path, so there is no local computation to fight over it.
        {
            const int32_t leanErr = (int16_t) ((uint16_t) mTargetLean[slot] - (uint16_t) pl->unk_0C0);
            pl->unk_0C0 = (s16) ((f32) pl->unk_0C0 + (f32) leanErr * followAlpha);
        }
        // v19: the owner's steering accumulator. Three camera functions read
        // nothing else to decide how far to swing the view behind a kart that is
        // drifting (camera.c:855, :977) or turning (:789), and one of them also
        // picks its tracking speed from it. Mirroring the lean angle alone was
        // actively harmful: the drift branch then took its "unk_078 == 0" path,
        // parked camera->unk_B0 and dropped the follow limit to 100, so a client
        // watching its own drifting kart got a locked, laggy camera - reported as
        // "when I drift with the new smoke I cannot steer". Copied straight: the
        // camera already eases with move_s16_towards, so no smoothing is wanted.
        pl->unk_078 = mTargetSteer[slot];
        // v20: the drift charge tier + timer. Copied straight rather than eased:
        // the tier is read only when a smoke puff SPAWNS (set_drift_particles
        // picks the colour from it), and the timer only crosses one threshold
        // (0x32 -> the bigger sprite), so smoothing them would buy nothing and a
        // smoothed tier would smear the colour steps. Written here, after the
        // game's own update has run for this frame and before the particle update
        // and render that read it, so nothing local can overwrite it in between.
        pl->driftState = (s16) mTargetDriftState[slot];
        pl->driftDuration = (s32) mTargetDriftTimer[slot];
        pl->rotation[1] = (s16) LerpAngle((uint16_t) pl->rotation[1], mTargetRot[slot], followAlpha);
        pl->speed = FromFix16(mTargetSpeed[slot]);
        pl->currentSpeed = pl->speed;
        // v24: engine sound input, copied straight from the owner. This is the
        // value the audio engine reads for the bank-3 engine voice: its pointer
        // is handed to play_sound at start (func_800C9A88 -> func_800C1C88), it
        // rescales the playing voice every frame (func_800C1E2C: unk_098 / 1569
        // + 0.35), and the idle/rev transitions threshold it (func_800C5E38,
        // func_800C6108). The movement path writes it on CPU/human karts; a puppet
        // skips that path, so mirror the owner's value rather than recomputing
        // (speed is a displacement scale here, not the audio's 0..4100 scale).
        pl->unk_098 = (f32) mTargetEngine[slot];
        // v24: owner's throttle bit, re-asserted every frame from the last snapshot.
        // The engine/skid audio state machine keys on it (func_800C5D04, func_800C6108),
        // and the movement path that runs between snapshots can clear it locally, so
        // applying it only on snapshot arrival would let a puppet's engine voice flicker.
        if (mPrevFlags2[slot] & 2u) {
            pl->kartProps |= THROTTLE;
        } else {
            pl->kartProps &= ~THROTTLE;
        }
        // Force a model refresh every frame, the way a locally driven kart gets
        // one for free. init_render_player (render_player.c:211-259) queues a
        // kart's model in three tiers: the tight cone at :211, the wider cone at
        // :225, and a last resort at :244 that only queues when the animation
        // frame jumped by more than 0x13 OR D_80165190 says "reload". A local/CPU
        // kart satisfies that from its own controller path (player_controller.c
        // :598-620 raises CHANGING_ANIMATION and its frame selector swings as it
        // accelerates, drifts and gets hit). A puppet's animation state is only
        // what the snapshot mirrors, so its frame selector can sit still for long
        // stretches: a kart CLOSE enough to fail both cones - exactly an overtake
        // alongside the driver - then never gets queued and draws as nothing.
        // D_80165190 is the engine's own "reload this kart" flag and NetPuppet
        // already raises it for the squish/recovery pops (:1635, :1640); raising
        // it every frame is the same request, just unconditional.
        // FIXED ON: a puppet's animation state can sit still while it is close
        // enough to fail the render cone tiers; raising the engine's own reload
        // request unconditionally keeps it drawn on every machine.
        D_80165190[0][pid] = 1;
        // Toggleable probe (Developer > "Netplay Puppet Debug") for the "a kart
        // overtaking me disappears" report. Dumps, per puppet row every 250 ms,
        // exactly the numbers that decide whether it gets drawn: the vanilla draw
        // gate is a cone with its apex at camera1 spanning +/-58 deg (see
        // check_player_camera_collision in render_player.c and the radii in
        // func_80039AE4, spawn_players.c), so |ang| over ~58 or dist over the
        // per-mode radius means the cull rejected it. `draw` is the gate bit the
        // RENDER pass latched (player->unk_002 bit 1, written in func_8001F9E4) -
        // one frame stale, but authoritative. `y` separates the height hypothesis
        // (a puppet never runs collision, so its y only ever comes off the wire)
        // from the cull hypothesis, and `err`/`age` quantify how far the puppet
        // lags the pose its owner actually has.
        // Gated on the tick counter rather than a static deadline on purpose: a
        // deadline would be consumed by the first puppet row in the loop and the
        // rest of that frame's rows would be skipped, so a 3+ player race would
        // only ever show one kart. A tick modulus is the same value for every
        // row. 10 ticks is ~166 ms at the default gTickLogic of 2 - an overtake
        // at 350 units/s covers ~58 units between samples, fine enough to catch
        // the pass instead of only the moments before and after it.
        //
        // The modulus is a cvar because a DIFFERENT question needs a much finer
        // grid: comparing how the two machines each place the same kart requires
        // matching their samples in time, and at 167 ms spacing a kart has moved
        // ~9 units between samples - so any such comparison is dominated by
        // sampling travel, not by the disagreement being measured. One past
        // analysis made exactly that mistake and reported the artifact as lag.
        // gNetPuppetDebugEvery=1 samples every tick (~17 ms, <1 unit of travel),
        // which makes the cross-machine comparison valid at the cost of a much
        // bigger log. Leave it at 10 for the occlusion/overtake questions.
        // Default 1 (every tick, ~17 ms) rather than the original 10: the probe is already
        // gated on gNetPuppetDebug, and a finer grid is what makes two otherwise-unusable
        // measurements possible - resolving the real snapshot arrival cadence (a 167 ms
        // probe aliases anything faster than 6 Hz, which hid the answer once already), and
        // comparing the two instances' views of the same kart in time without the sampling
        // travel of the gap between samples swamping the difference. A 43 s race costs a
        // few thousand extra warning lines, which the diagnostics are read from anyway.
        s32 probeEvery = (s32) CVarGetInteger("gNetPuppetDebugEvery", 1);
        if (probeEvery < 1) {
            probeEvery = 1; // a zero modulus is a divide-by-zero; "off" is gNetPuppetDebug
        }
        if (CVarGetInteger("gNetPuppetDebug", 0) != 0 && (gTickCounter % (u32) probeEvery) == 0) {
            const uint64_t probeNow = (uint64_t) std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count();
            {
                constexpr f32 kProbePi = 3.14159265358979f;
                const f32 vx = pl->pos[0] - camera1->pos[0];
                const f32 vz = pl->pos[2] - camera1->pos[2];
                // Engine angle convention: X pairs with sins(theta) and Z with
                // coss(theta), and a raw s16 turn maps to radians as
                // s16 * pi/32768 (0x8000 == 180 deg). atan2f(x, z) therefore
                // returns the heading in engine convention directly.
                f32 rel = atan2f(vx, vz) - (f32) camera1->rot[1] * (kProbePi / 32768.0f);
                rel = atan2f(sinf(rel), cosf(rel)); // wrap to [-pi, pi]
                const s32 drawn = (pl->unk_002 & UNK_002_UNKNOWN_0x2) ? 1 : 0;
                // No culling on PC: every kart is drawn, so `draw` is always 1 and
                // `incone` is purely informational geometry (the old +/-58 deg cone
                // test, apex at the camera, corners A/B on the rot +/- 0x293C rays at
                // radius D_80165578 and C on the rot + 0x5FFA ray at radius
                // D_8016557A). Engine angle convention: X goes with sins, Z with coss.
                const f32 probeDist = sqrtf(vx * vx + vz * vz);
                s16 gateHalf;
                switch (gActiveScreenMode) {
                    case SCREEN_MODE_1P:
                        gateHalf = 0x293C; // 58 deg
                        break;
                    case SCREEN_MODE_2P_SPLITSCREEN_HORIZONTAL:
                    case SCREEN_MODE_2P_SPLITSCREEN_VERTICAL:
                        gateHalf = 0x3058;
                        break;
                    default:
                        gateHalf = 0x1FFE;
                        break;
                }
                // u16 on purpose: sins/coss take u16 turn angles and the vanilla
                // caller relies on the int->u16 wrap for negative angles, which a
                // float->u16 conversion would not reproduce.
                const u16 camRot = (u16) camera1->rot[1];
                const u16 angA = (u16) (camRot - (u16) gateHalf);
                const u16 angB = (u16) (camRot + (u16) gateHalf);
                const u16 angC = (u16) (camRot + 0x5FFA);
                const f32 ax = sins(angA) * (f32) D_80165578 + camera1->pos[0];
                const f32 az = coss(angA) * (f32) D_80165578 + camera1->pos[2];
                const f32 bx = sins(angB) * (f32) D_80165578 + camera1->pos[0];
                const f32 bz = coss(angB) * (f32) D_80165578 + camera1->pos[2];
                const f32 cx = sins(angC) * (f32) D_8016557A + camera1->pos[0];
                const f32 cz = coss(angC) * (f32) D_8016557A + camera1->pos[2];
                const f32 kx = pl->pos[0];
                const f32 kz = pl->pos[2];
                const f32 e1 = (az - kz) * (bz - kx) - (bz - kz) * (ax - kx);
                const f32 e2 = (bz - kz) * (cx - kx) - (cz - kz) * (bx - kx);
                const f32 e3 = (cz - kz) * (ax - kx) - (az - kz) * (cx - kx);
                const s32 inCone = ((e1 >= 0 && e2 >= 0 && e3 >= 0) || (e1 <= 0 && e2 <= 0 && e3 <= 0)) ? 1 : 0;
                // fwd/lat are the puppet's position in camera space (fwd > 0 = in
                // front of the camera). These are the decisive pair: a kart that is
                // physically BESIDE the local driver but rendered with fwd < 0 is
                // out of frame because the puppet lags, not because anything culled
                // it - and note the +/-58 deg gate is WIDER than the visible frame
                // (fieldOfView is 40-60 deg VERTICAL, ~+/-37 horizontal at 4:3), so a
                // kart inside this cone was never on screen to begin with. That is
                // why exempting puppets from the cull cannot make them visible.
                const f32 fwd = vx * sins((u16) camera1->rot[1]) + vz * coss((u16) camera1->rot[1]);
                const f32 lat = vx * coss((u16) camera1->rot[1]) - vz * sins((u16) camera1->rot[1]);
                // `me=` is THIS machine's own kart in absolute world space. It is
                // what makes the two logs comparable: the rendered error of a puppet
                // cannot be seen from one machine alone, because `err` only measures
                // the gap to our own (already stale) dead-reckoned target. Diff the
                // driver's absolute position as its own machine reports it (me= on
                // that log) against the same driver as seen by the peer (the
                // PuppetDbg row for his slot, converted back to world by undoing
                // camera1), at matching wall-clock stamps. Clock sync is not needed:
                // absolute course positions are the shared reference.
                // onframe= projects the puppet into NDC the way guPerspectiveF
                // does (fieldOfView is VERTICAL, aspect gScreenAspect), so it
                // answers the question the cull cone cannot: was the kart inside
                // the visible frame? onframe=0 means "correctly not visible",
                // onframe=1 while the driver says he is invisible means the kart
                // projected on screen and something else hid it (model not loaded,
                // depth, alpha). This is the discriminator between "the camera
                // never showed him" and "the renderer dropped him".
                const f32 halfV = tanf(camera1->fieldOfView * 0.5f * (kProbePi / 180.0f));
                const f32 ndcY = (halfV > 0.0f && fwd > 1.0f) ? ((pl->pos[1] - camera1->pos[1]) / fwd) / halfV : 9.0f;
                const f32 ndcX =
                    (halfV > 0.0f && fwd > 1.0f) ? (lat / fwd) / (halfV * gScreenAspect) : 9.0f;
                const s32 onFrame = (fwd > 1.0f && fabsf(ndcX) <= 1.0f && fabsf(ndcY) <= 1.0f) ? 1 : 0;
                // lagms= is the whole complaint in one honest number: how many milliseconds
                // BEHIND the owner's real position (the raw snapshot) this machine draws that
                // kart, computed right here from the same variables the follow used, so no
                // offline reconstruction from text can get the units, the sampling or the
                // clock wrong - each of which has produced one wrong figure in this hunt.
                // err= is distance to the LEAD-ADVANCED target, not to truth, which is why
                // err looked small (4-5) while the kart was really ~20 units behind truth.
                // B2: error is measured against the RAW PACKET (truth, as close as it
                // gets on the wire) minus the lag this draw carries, RENDERED ONLY.
                // It must not be measured against tx/tz: after the gain is applied,
                // pos has converged onto that estimate in one tick, so the value is a
                // tautology - it read 0.0 at follow=100 for the whole race and hid a
                // 2x rubber band that the step analysis caught. Comparing to the
                // packet, with the lead subtracted, is the honest lag of the drawn
                // kart and is what "rawerr" always meant.
                const f32 drawLagMs = (f32) (probeNow - net.LastStateMs(slot));
                const f32 lagUnits = drawLagMs * 0.016f; // ~1 logic tick of travel
                const f32 rawErrX = pl->pos[0] - mRawPacketPos[slot][0];
                const f32 rawErrZ = pl->pos[2] - mRawPacketPos[slot][2];
                const f32 rawErr = fmaxf(0.0f, sqrtf(rawErrX * rawErrX + rawErrZ * rawErrZ) - lagUnits);
                // How far behind the newest packet the drawn kart sits this frame -
                // that is the interpolation buffer, and it is the thing to read when
                // judging "the remote kart looks offset". (Field name kept as `lead`
                // so existing log greps still work.)
                const f32 leadApplied = sqrtf((tx - FromFix16(mTargetPos[slot][0])) *
                                                  (tx - FromFix16(mTargetPos[slot][0])) +
                                              (tz - FromFix16(mTargetPos[slot][2])) *
                                                  (tz - FromFix16(mTargetPos[slot][2])));
                char probe[576];
                snprintf(probe, sizeof(probe),
                         "[PuppetDbg] slot%u pid%d pw=(%d,%d,%d) prot=%d tgt=(%d,%d,%d) "
                         "rawerr=%6.1f lead=%6.1f follow=%3d "
                         "fwd=%+6.0f lat=%+6.0f dist=%6.0f ang=%+6.1f y=%+6.0f "
                         "ndc=(%+.2f,%+.2f) onframe=%u reload=%u refresh=%d "
                         "err=%6.0f age=%4llums draw=%u incone=%u rad=%d spd=%5.1f fov=%3.0f asp=%4.2f cull=%u "
                         "me=(%d,%d,%d) myrot=%d camrot=%d",
                         (unsigned) slot, (int) pid, (int) pl->pos[0], (int) pl->pos[1], (int) pl->pos[2],
                         (int) pl->rotation[1], (int) (mTargetPos[slot][0] / 65536),
                         (int) (mTargetPos[slot][1] / 65536), (int) (mTargetPos[slot][2] / 65536),
                         rawErr, leadApplied, (int) (followAlpha * 100.0f + 0.5f),
                         fwd, lat, probeDist, rel * (180.0f / kProbePi),
                         pl->pos[1] - camera1->pos[1], ndcX, ndcY, (unsigned) onFrame,
                         // FIXED ON: the puppet model-refresh request is unconditional
                         // now (no per-machine toggle).
                         1u, (int) D_80165190[0][pid],
                         dist,
                         (unsigned long long) (probeNow - net.LastStateMs(slot)), (unsigned) drawn,
                         (unsigned) inCone, (int) D_80165578, pl->speed, camera1->fieldOfView, gScreenAspect,
                         // No culling on PC: the column stays in the line (tools parse it)
                         // and always reads 0.
                         0u, (int) gPlayers[0].pos[0],
                         (int) gPlayers[0].pos[1], (int) gPlayers[0].pos[2], (int) gPlayers[0].rotation[1],
                         (int) camera1->rot[1]);
                // warn, not info: Context::InitLogging sets the runtime logger
                // level to warn for release builds, so an info line never reaches
                // the log file in the build this diagnostic is used with.
                SPDLOG_WARN("{}", probe);
            }
        }
        // Held-item replicas orbit with player->orientationMatrix, which the
        // player physics maintains - and puppets skip the physics entirely
        // (flat-ground yaw-only approximation, same as player_controller's
        // simplified path). Without this the replica circles in stale frames.
        calculate_orientation_matrix(pl->orientationMatrix, 0.0f, 1.0f, 0.0f, pl->rotation[1]);

        // Boo: run the vanilla fade for boo-puppets. It ramps player->alpha
        // and gPlayerOtherScreensAlpha down while the effect timer is inside
        // BOO_EFFECT_DURATION and back up after, using the start time seeded
        // on the rising edge above; it also clears BOO_EFFECT itself when the
        // fade-out completes. The owner's machine runs the same function from
        // its controller path, so both screens fade together. (BECOME_
        // INVISIBLE is not mirrored: every reader gates it on PLAYER_HUMAN,
        // which puppets deliberately do not have.)
        if (pl->effects & BOO_EFFECT) {
            apply_boo_effect(pl, (s8) pid);
        }

        // Floating name tag over each remote kart. Spawned lazily because the
        // scene change that starts the race wipes actors; FollowPlayer mode
        // re-reads gPlayers[PlayerIndex].pos every tick, so the tag tracks the
        // puppet for free. AText::Draw hides the tag belonging to the camera's
        // own player, so the local kart (playerId 0) never gets one.
        // Never over our own kart: under full host authority our slot goes through
        // this loop too, and while AText::Draw hides the camera player's tag, the
        // freecam and any future second view would show it.
        if (slot == localSlot) {
            continue;
        }
        mNameTag[slot] = LiveTag(mNameTag[slot]);
        if (mNameTag[slot] == nullptr && info.name[0] != '\0') {
            mNameTag[slot] = AText::Spawn(info.name, FVector(pl->pos[0], pl->pos[1], pl->pos[2]),
                                          FVector(1.0f, 1.0f, 1.0f), AText::FOLLOW_PLAYER, (int16_t) pid);
        }
    }
}

// Puppet karts are deliberately exempt from the player-vs-actor collision
// loop, so free items would otherwise pass straight through one on every
// screen except the owner's (where vanilla resolves the hit for the real
// kart). Consume the local replica here and start the same effect the vanilla
// collision path queues (spinout for green shells and bananas, somersault for
// red/blue, vertical tumble for fake boxes). Puppets skip the trigger pass, so
// call the effect functions directly; the owner's real kart hits its own local
// copy via vanilla at the same gameplay moment, and the snapshot mirror keeps
// the effect bits alive on both screens until the spin ends.
static void PruneItemsInsidePuppets() {
    const size_t n = CM_GetActorSize();
    for (size_t i = 0; i < n; i++) {
        struct Actor* actor = CM_GetActor(i);
        if (actor == nullptr || actor->flags == 0) {
            continue;
        }
        const bool shell = actor->state == MOVING_SHELL && (actor->type == ACTOR_GREEN_SHELL ||
                                                            actor->type == ACTOR_RED_SHELL ||
                                                            actor->type == ACTOR_BLUE_SPINY_SHELL);
        // Ground bananas (state 4) must be consumed too: after landing vanilla
        // flips DROPPED -> BANANA_ON_GROUND, and a puppet-only check would let
        // that end state phase through the puppet forever - the banana would
        // never disappear on the puppet's screen while its owner still owns
        // the copy on theirs.
        const bool banana =
            actor->type == ACTOR_BANANA && (actor->state == DROPPED_BANANA || actor->state == BANANA_ON_GROUND);
        const bool fakeBox = actor->type == ACTOR_FAKE_ITEM_BOX && actor->state == FAKE_ITEM_BOX_ON_GROUND;
        if (!shell && !banana && !fakeBox) {
            continue;
        }
        for (s32 pid = 1; pid < NUM_PLAYERS; pid++) {
            if (!((sPuppetMask >> pid) & 1u)) {
                continue;
            }
            if (OwnerPid(actor) == pid) {
                continue; // the puppet's own just-released shell spawns on it
            }
            Player* pl = &gPlayers[pid];
            if (!(pl->type & PLAYER_EXISTS)) {
                continue;
            }
            if (pl->effects & BOO_EFFECT) {
                continue; // boo: pass through untouched; the item SURVIVES
                           // (vanilla Boo is intangible, unlike Star)
            }
            if (NetplaySessionActive() && (pl->type & PLAYER_INVISIBLE_OR_BOMB) != 0 &&
                (pl->type & PLAYER_UNKNOWN_0x40) == 0 && gPlayerBalloonCount[pid] < 0) {
                continue; // detonated ghost: same intangible obstacle behavior
            }
            if (query_collision_player_vs_actor_item(pl, actor) != COLLISION) {
                continue;
            }
            // ponytail: no per-kart hit cooldown here; the snapshot flags on
            // the owner decay on their own, so a second shell in the same
            // window can restart the tumble. Upgrade path: mirror a hit id.
            // Star: vanilla still consumes the item but wipes the queued
            // tumble trigger; do the same for the puppet (its STAR_EFFECT bit
            // arrives via the snapshot mirror).
            // Bugfix round 2: in Battle netplay the victim's owner machine may
            // not see this overlap (its replica was killed by Consume before its
            // own collision tick) -> the local effect call below never reached
            // the victim's REAL kart, and popping the puppet's balloon here got
            // mirrored back. Emit the hit (the victim owner raises its trigger
            // on receipt) and let the owner's snapshot mirror the tumble back.
            // Star and Boo stay immune exactly like the vanilla collision path.
            NetReportBattleHit(OwnerPid(actor), (s32) pid, (s32) NetItemForActor(actor->type));
            if (gModeSelection != BATTLE && !(pl->effects & STAR_EFFECT)) {
                if (actor->type == ACTOR_GREEN_SHELL) {
                    if (!(pl->effects & 0x400)) {
                        func_8008C528(pl, (s8) pid); // low tumble / spinout
                    }
                } else if (fakeBox) {
                    trigger_vertical_tumble(pl, (s8) pid); // the box "explodes" the kart
                } else if (banana) {
                    // No effect applied: the banana spin is the 0x800 effect,
                    // animated only by the controller path puppets skip (and
                    // nothing would clear the bit here). The owner's kart does
                    // spin for real on its own machine; that spin reaches this
                    // screen through the snapshot's rotation + speed streams.
                } else if (!(pl->effects & HIT_BY_ITEM_EFFECT)) {
                    trigger_high_tumble(pl, (s8) pid); // red/blue: somersault
                }
            }
            if (fakeBox) {
                BroadcastFreeConsume(actor); // report while still ON_GROUND
                actor->state = 2;            // same deflate the vanilla hit leaves behind
                actor->flags = -0x8000;
                actor->unk_04 = 0;
            } else {
                destroy_destructable_actor(actor); // reports via ReportItemHit
            }
            break;
        }
    }
}

// A free item this machine owns-or-represents just died to a collision. Tell
// every machine to kill its copy: vanilla removes a track item globally, but
// each machine simulates its own replica, so without this the owner's real
// banana survives forever (and third peers keep a ghost). Only a kill that
// happened *here* originates the event; the reentrancy guard below stops the
// destroy inside ConsumeFreeItem from echoing it back.
// ponytail: free items carry no instance id, so peers match by owner + type +
// position (see FindFreeItemActorNear). Fine for LAN, where every machine
// simulated the same actor from the same Use event.
static bool sApplyingRemoteEvents = false;

static void BroadcastFreeConsume(struct Actor* actor) {
    if (sApplyingRemoteEvents) {
        return;
    }
    NetSession& net = NetSession::Instance();
    const uint8_t itemId = NetItemForActor(actor->type);
    if (itemId == 0 || !FreeHitState(actor->type, actor->state)) {
        return;
    }
    EventPayload ev{};
    ev.type = (uint8_t) ItemEvent::Consume;
    ev.slot = SlotForPlayerId(OwnerPid(actor), net.LocalSlot());
    ev.itemId = itemId;
    ev.targetSlot = net.LocalSlot(); // origin tag: the echo filter skips this one
    ev.x = ToFix16(actor->pos[0]);
    ev.y = ToFix16(actor->pos[1]);
    ev.z = ToFix16(actor->pos[2]);
    net.BroadcastItemEvent(ev);
}

// One-pass scan of the engine actor list. Two reports for items this machine
// drives: Equip when a replicated item actor appears (pickup or attach), and
// Use when one flips held->free (throw/drop), with the release position and
// velocity. Runs after update_course_actors (the session Tick is glued to the
// end of the frame), so the state and velocity the engine set are visible. No
// engine throw site needs patching: triple shells and banana bunches spawn
// plain children that hit the same transitions.
void NetPuppet::SyncItems(NetSession& net) {
    const size_t n = CM_GetActorSize();
    mItemPrevState.resize(n, -1);
    const uint8_t localSlot = net.LocalSlot();

    for (size_t i = 0; i < n; i++) {
        struct Actor* actor = CM_GetActor(i);
        if (actor == nullptr || actor->flags == 0) {
            mItemPrevState[i] = -1;
            continue;
        }
        const uint8_t itemId = NetItemForActor(actor->type);
        const int16_t prev = mItemPrevState[i];
        mItemPrevState[i] = actor->state;
        if (itemId == 0) {
            continue;
        }
        const s32 pid = OwnerPid(actor);
        if (!NetLocalDrivesPlayer(pid)) {
            continue; // puppet: its owner machine reports this entity
        }
        // A recycled actor slot always passes through a flags==0 frame before
        // reuse (destroy clears flags in the same frame the watcher runs), so
        // prev < 0 means "actor just appeared" -> exactly one Equip per pickup.
        if (prev < 0 && EquipLike(actor->type, actor->state)) {
            EventPayload ev{};
            ev.type = (uint8_t) ItemEvent::Equip;
            ev.slot = SlotForPlayerId(pid, localSlot);
            ev.itemId = itemId;
            ev.targetSlot = kNoSlot;
            net.BroadcastItemEvent(ev);
            continue;
        }
        if (prev < 0 || !HeldLike(actor->type, (s16) prev) || !FreeLike(actor->type, actor->state)) {
            continue;
        }

        EventPayload ev{};
        ev.type = (uint8_t) ItemEvent::Use;
        ev.slot = SlotForPlayerId(pid, localSlot);
        ev.itemId = itemId;
        // Child-of-parent releases carry their slot id in targetSlot so peers
        // can flip the matching orbiting replica instead of spawning twice.
        // Only a TRIPLE/bunch previous state marks a child: a single shell
        // also passes through RELEASED_SHELL on its way to MOVING.
        ev.targetSlot = kNoSlot;
        if (actor->type == ACTOR_BANANA) {
            if (prev == FIRST_BANANA_BUNCH_BANANA || prev == BANANA_BUNCH_BANANA) {
                ev.targetSlot = (uint8_t) ((struct BananaActor*) actor)->bananaId;
            }
        } else if (actor->type != ACTOR_FAKE_ITEM_BOX) {
            if (prev == TRIPLE_GREEN_SHELL || prev == TRIPLE_RED_SHELL) {
                ev.targetSlot = (uint8_t) (s32) ((struct ShellActor*) actor)->shellId;
            }
        }
        ev.x = ToFix16(actor->pos[0]);
        ev.y = ToFix16(actor->pos[1]);
        ev.z = ToFix16(actor->pos[2]);
        ev.vx = ToFix16(actor->velocity[0]);
        ev.vy = ToFix16(actor->velocity[1]);
        ev.vz = ToFix16(actor->velocity[2]);
        ev.extra = actor->type == ACTOR_BANANA ? (int32_t) ((struct BananaActor*) actor)->unk_04 : 0;
        net.BroadcastItemEvent(ev);
    }
}

// Locate a live item actor by owner + wire id. childId (a triple shell slot or
// banana-bunch index) selects the child of a parent actor; pass kNoSlot for a
// top-level item. Only held/orbiting states match: consumers either flip the
// owner's replica (held by definition) or consume the owner's real item, which
// is still held on its machine (an item that was released needs no consume).
struct Actor* FindItemActor(s32 pid, uint8_t itemId, uint8_t childId) {
    const size_t n = CM_GetActorSize();
    for (size_t i = 0; i < n; i++) {
        struct Actor* a = CM_GetActor(i);
        if (a == nullptr || a->flags == 0 || OwnerPid(a) != pid) {
            continue;
        }
        switch (itemId) {
            case (uint8_t) NetItem::Banana:
                if (a->type == ACTOR_BANANA &&
                    (childId == kNoSlot
                         ? a->state == HELD_BANANA
                         : (a->state == FIRST_BANANA_BUNCH_BANANA || a->state == BANANA_BUNCH_BANANA) &&
                               (s32) ((struct BananaActor*) a)->bananaId == (s32) childId)) {
                    return a;
                }
                break;
            case (uint8_t) NetItem::GreenShell:
                if (a->type == ACTOR_GREEN_SHELL &&
                    (childId == kNoSlot ? a->state == HELD_SHELL
                                        : a->state == TRIPLE_GREEN_SHELL &&
                                              (s32) ((struct ShellActor*) a)->shellId == (s32) childId)) {
                    return a;
                }
                break;
            case (uint8_t) NetItem::RedShell:
                if (a->type == ACTOR_RED_SHELL &&
                    (childId == kNoSlot ? a->state == HELD_SHELL
                                        : a->state == TRIPLE_RED_SHELL &&
                                              (s32) ((struct ShellActor*) a)->shellId == (s32) childId)) {
                    return a;
                }
                break;
            case (uint8_t) NetItem::BlueSpinyShell:
                if (a->type == ACTOR_BLUE_SPINY_SHELL && a->state == HELD_SHELL) {
                    return a;
                }
                break;
            case (uint8_t) NetItem::FakeItemBox:
                if (a->type == ACTOR_FAKE_ITEM_BOX && a->state == HELD_FAKE_ITEM_BOX) {
                    return a;
                }
                break;
        }
    }
    return nullptr;
}

// A local kart hit one of our actors. Held/orbiting replicas of a puppet's
// item are the interesting case: the owner's machine could not resolve this
// collision (its victim is the puppet, and puppets are exempt from being
// hit), so it must be told to consume the real item. Damage and tumble are
// already applied locally.
// Ceiling: an expiring replica also reports, which can consume the owner's
// copy slightly early. Both copies expire on their own timers anyway.
void NetPuppet::ReportItemHit(struct Actor* actor) {
    if (!mRacing) {
        return;
    }
    NetSession& net = NetSession::Instance();
    if (net.GetRole() == Role::Offline || net.IsSoloTest()) {
        return;
    }
    const uint8_t itemId = NetItemForActor(actor->type);
    if (itemId == 0) {
        return;
    }
    if (!HeldLike(actor->type, actor->state)) {
        // A FREE item just died here (a local kart's vanilla collision, a
        // puppet prune, an out-of-bounds despawn). Vanilla removes track items
        // globally, so every machine must lose its copy - the owner's real one
        // included. Dying/parent states are filtered inside the helper.
        BroadcastFreeConsume(actor);
        return;
    }
    const s32 pid = OwnerPid(actor);
    if (!NetIsPuppetPlayer(pid)) {
        return; // locally driven owner: the hit resolved here is authoritative
    }
    EventPayload ev{};
    ev.type = (uint8_t) ItemEvent::Hit;
    ev.slot = SlotForPlayerId(pid, net.LocalSlot());
    ev.itemId = itemId;
    ev.targetSlot = kNoSlot;
    if (actor->type == ACTOR_BANANA &&
        (actor->state == FIRST_BANANA_BUNCH_BANANA || actor->state == BANANA_BUNCH_BANANA)) {
        ev.targetSlot = (uint8_t) ((struct BananaActor*) actor)->bananaId;
    } else if (actor->state == TRIPLE_GREEN_SHELL || actor->state == TRIPLE_RED_SHELL) {
        ev.targetSlot = (uint8_t) (s32) ((struct ShellActor*) actor)->shellId;
    }
    net.BroadcastItemEvent(ev);
}

void NetPuppet::SpawnHeldReplica(uint8_t itemId, int8_t pid) {
    Player* pl = &gPlayers[pid];
    Vec3f pos = { pl->pos[0], pl->pos[1], pl->pos[2] };
    Vec3f vel = { 0.0f, 0.0f, 0.0f };
    Vec3s rot = { 0, 0, 0 };
    s16 actorType = ACTOR_BANANA;
    switch (itemId) {
        case (uint8_t) NetItem::Banana:
            actorType = ACTOR_BANANA;
            break;
        case (uint8_t) NetItem::GreenShell:
            actorType = ACTOR_GREEN_SHELL;
            break;
        case (uint8_t) NetItem::RedShell:
            actorType = ACTOR_RED_SHELL;
            break;
        case (uint8_t) NetItem::BlueSpinyShell:
            actorType = ACTOR_RED_SHELL; // flipped below, exactly like use_blue_shell_item
            break;
        case (uint8_t) NetItem::FakeItemBox:
            actorType = ACTOR_FAKE_ITEM_BOX;
            break;
        case (uint8_t) NetItem::TripleGreenShell:
            actorType = ACTOR_TRIPLE_GREEN_SHELL;
            break;
        case (uint8_t) NetItem::TripleRedShell:
            actorType = ACTOR_TRIPLE_RED_SHELL;
            break;
        case (uint8_t) NetItem::BananaBunch:
            actorType = ACTOR_BANANA_BUNCH;
            break;
        default:
            return;
    }
    const s16 index = add_actor_to_empty_slot(pos, rot, vel, actorType);
    if (index < 0) {
        return; // actor list full: the puppet just shows no item here
    }
    struct Actor* actor = CM_GetActor((size_t) index);
    switch (itemId) {
        case (uint8_t) NetItem::Banana: {
            struct BananaActor* b = (struct BananaActor*) actor;
            b->playerId = (s16) pid;
            b->state = HELD_BANANA;
            break;
        }
        case (uint8_t) NetItem::FakeItemBox: {
            struct FakeItemBox* b = (struct FakeItemBox*) actor;
            // playerId lives at 0x24, the same offset the collision handler
            // reads as velocity[0], so this one field feeds both. A puppet pid
            // is 1..7, so it never equals a local victim's index 0 and the hit
            // resolves instead of being filtered as a self-drop.
            b->playerId = (f32) pid;
            b->state = HELD_FAKE_ITEM_BOX;
            break;
        }
        case (uint8_t) NetItem::TripleGreenShell:
        case (uint8_t) NetItem::TripleRedShell: {
            // Mirrors use_triple_shell_item: the engine then spawns the three
            // children and orbits them around the puppet on its own.
            TripleShellParent* p = (TripleShellParent*) actor;
            p->state = 0;
            p->rotVelocity = 0x05B0;
            p->rotAngle = -0x8000;
            p->playerId = (s16) pid;
            p->shellsAvailable = 0;
            p->firePressed = 0.0f;
            break;
        }
        case (uint8_t) NetItem::BananaBunch: {
            // Mirrors use_banana_bunch_item; children spawn over the next
            // frames around the puppet, same state machine as the owner.
            struct BananaBunchParent* p = (struct BananaBunchParent*) actor;
            p->state = 0;
            p->playerId = (s16) pid;
            break;
        }
        default: {
            struct ShellActor* s = (struct ShellActor*) actor;
            if (itemId == (uint8_t) NetItem::BlueSpinyShell) {
                actor->type = ACTOR_BLUE_SPINY_SHELL;
            }
            s->playerId = (s16) pid;
            s->state = HELD_SHELL;
            s->rotVelocity = 0;
            s->rotAngle = itemId == (uint8_t) NetItem::RedShell ? (s16) (pl->rotation[1] - 0x8000) : (s16) -0x8000;
            break;
        }
    }
}

// The owner threw its held item: flip the matching replica in place instead of
// spawning a duplicate. Returns false when no replica exists (event crossed
// during a respawn), letting the caller fall back to a plain free spawn.
bool NetPuppet::ReleaseHeldReplica(const EventPayload& ev, int8_t pid) {
    struct Actor* rep = FindItemActor(pid, ev.itemId, ev.targetSlot);
    if (rep == nullptr) {
        return false;
    }
    Vec3f pos = { FromFix16(ev.x), FromFix16(ev.y), FromFix16(ev.z) };
    Vec3f vel = { FromFix16(ev.vx), FromFix16(ev.vy), FromFix16(ev.vz) };
    for (int axis = 0; axis < 3; axis++) {
        rep->pos[axis] = pos[axis];
        rep->velocity[axis] = vel[axis];
    }
    switch (ev.itemId) {
        case (uint8_t) NetItem::Banana: {
            struct BananaActor* b = (struct BananaActor*) rep;
            b->state = DROPPED_BANANA;
            b->unk_04 = (s16) (ev.extra > 0 ? ev.extra : 0xB4);
            if (ev.targetSlot != kNoSlot) {
                // Bunch child: mirror drop_banana_in_banana_bunch bookkeeping
                // so the parent's chain and counter stay consistent.
                s16 parentIndex = b->parentIndex;
                if (parentIndex >= 0) {
                    struct BananaBunchParent* parent = (struct BananaBunchParent*) GET_ACTOR(parentIndex);
                    if (parent->type == ACTOR_BANANA_BUNCH) {
                        parent->bananasAvailable -= 1;
                        if (ev.targetSlot < 5) {
                            parent->bananaIndices[ev.targetSlot] = -1;
                        }
                    }
                }
                if (b->elderIndex != -1) {
                    ((struct BananaActor*) GET_ACTOR(b->elderIndex))->youngerIndex = -1;
                }
            }
            return true;
        }
        case (uint8_t) NetItem::FakeItemBox: {
            struct FakeItemBox* b = (struct FakeItemBox*) rep;
            // struct FakeItemBox::playerId lives at 0x24 - the same bytes as
            // Actor::velocity[0] that the shared write above just overwrote
            // with the thrower's speed. Without this the box loses its owner
            // (collision filters, hit sounds and the DRAG clear all read it),
            // and update_actor_fake_item_box indexes gPlayers with the speed
            // value -> out-of-bounds write.
            b->playerId = (f32) pid;
            // Vanilla's release: state 1, 100-frame hit window, and targetY
            // from a terrain probe (ground + 8.66) instead of the raw release
            // height, which used to leave peer boxes sunk into the floor.
            func_802A1064(b);
            return true;
        }
        default: { // shells (single and triple children)
            struct ShellActor* s = (struct ShellActor*) rep;
            s->state = MOVING_SHELL;
            s->someTimer = 0x001E;
            // B7 (plans/puppet-audio-plan.md): the replica jumps straight to
            // MOVING_SHELL, skipping vanilla's RELEASED_SHELL animation that
            // emits the throw whoosh + character grunt (actors/*/update.inc.c),
            // and vanilla gates those on PLAYER_HUMAN (a puppet has none), so
            // the thrower's owner heard the shell thrown while this machine
            // was silent. Play the same two one-shots here; func_800C9060 /
            // func_800C90F4 redirect puppets through the positional doppler
            // path (AudioPuppetSfx), so it fades with distance like any kart.
            if (NetIsPuppetPlayer((s32) pid)) {
                func_800C9060((u8) pid, 0x19008004U);
                func_800C90F4((u8) pid, (u32) (gPlayers[pid].characterId * 0x10) + 0x29008000U);
            }
            if (rep->type == ACTOR_BLUE_SPINY_SHELL) {
                add_blue_shell_in_unexpired_actor_list(CM_FindActorIndex(rep));
            } else if (rep->type == ACTOR_RED_SHELL) {
                add_red_shell_in_unexpired_actor_list(CM_FindActorIndex(rep));
            } else {
                add_green_shell_in_unexpired_actor_list(CM_FindActorIndex(rep));
            }
            if (ev.targetSlot != kNoSlot && s->parentIndex >= 0) {
                TripleShellParent* parent = (TripleShellParent*) GET_ACTOR(s->parentIndex);
                if (parent->type == ACTOR_TRIPLE_GREEN_SHELL || parent->type == ACTOR_TRIPLE_RED_SHELL) {
                    if (ev.targetSlot < 3) {
                        parent->shellIndices[ev.targetSlot] = -1.0f;
                    }
                    parent->shellsAvailable -= 1;
                }
            }
            return true;
        }
    }
}

// Hit report from a victim: the owner destroys its real item through the same
// engine path a local collision would have used (parent bookkeeping, hit
// animation, bunch chain drop all included), then tells everyone else to drop
// their held replica too - the item never went through a free state, so no
// Use event will ever reach them for it.
void NetPuppet::ConsumeHeldItem(const EventPayload& ev, int8_t pid) {
    if (!NetLocalDrivesPlayer(pid)) {
        return; // not my item: my replica (if any) goes away via the Stow event
    }
    struct Actor* real = FindItemActor(pid, ev.itemId, ev.targetSlot);
    if (real == nullptr) {
        return;
    }
    destroy_destructable_actor(real);
    NetSession& net = NetSession::Instance();
    if (!net.IsSoloTest()) {
        EventPayload stow = ev;
        stow.type = (uint8_t) ItemEvent::Stow;
        net.BroadcastItemEvent(stow);
    }
}

// Someone else's machine destroyed a free item we hold a copy of (or the real
// one, if we own it). Position-matched because free items carry no per-
// instance id: every machine simulated the same actor from the same Use event,
// so the twin of the destroyed one sits at (roughly) the impact position.
void NetPuppet::ConsumeFreeItem(const EventPayload& ev) {
    const s32 pid = PlayerIdForSlot(ev.slot, NetSession::Instance().LocalSlot());
    Vec3f pos = { FromFix16(ev.x), FromFix16(ev.y), FromFix16(ev.z) };
    struct Actor* mine = FindFreeItemActorNear(pid, ev.itemId, pos);
    if (mine == nullptr) {
        return; // our copy died on its own already (e.g. simultaneous despawn)
    }
    if (DyingState(mine->type, mine->state)) {
        destroy_actor(mine); // already mid-death: vanish it instead of replaying
    } else {
        destroy_destructable_actor(mine);
    }
}

// Boo steal, thief side. Vanilla's version (func_8007B040) scans the item
// windows in gObjectList, which on a networked machine only ever holds the
// karts this machine simulates - remote players are invisible to it. The
// per-snapshot windowItem byte mirrors every slot's window in mSlotKnownItem
// instead, so pick from there: lobby humans first (the funny case), AI filler
// rows as fallback. itemId is a raw game ITEM_* value - the same thing the
// window holds - so it goes straight back to the C caller and straight into
// the thief's own window.
int NetPuppet::BooStealGrant(int playerId, int* outItem) {
    NetSession& net = NetSession::Instance();
    if (net.GetRole() == Role::Offline || !mRacing) {
        return -1;
    }
    const uint8_t localSlot = net.LocalSlot();
    const uint8_t thiefSlot = (uint8_t) (playerId == 0 ? localSlot
                                                       : (playerId <= localSlot ? playerId - 1 : playerId));
    for (int pass = 0; pass < 2; pass++) {
        // Gather candidates so the pick is uniform among them, not biased to
        // the lowest slot number. pass 0 = lobby humans (the funny case),
        // pass 1 = AI filler rows: unclaimed slots whose window contents the
        // host still broadcasts, so both roles can see and steal them.
        uint8_t cand[kMaxPlayers];
        uint8_t n = 0;
        for (uint8_t s = 0; s < kMaxPlayers; s++) {
            if (s == thiefSlot || mSlotKnownItem[s] == ITEM_NONE) {
                continue;
            }
            const bool filler = !net.Slot(s).used;
            if (pass == 0 ? filler : !filler) {
                continue;
            }
            cand[n++] = s;
        }
        if (n == 0) {
            continue;
        }
        const uint8_t victim = cand[random_int((u16) n)];
        const uint8_t itemId = mSlotKnownItem[victim];
        // Claim it locally and tell everyone; the victim's machine resets its
        // real window and drops the held actor.
        mSlotKnownItem[victim] = ITEM_NONE;
        mSlotKnownItem[thiefSlot] = itemId;
        EventPayload ev{};
        ev.type = (uint8_t) ItemEvent::BooSteal;
        ev.slot = thiefSlot;
        ev.targetSlot = victim;
        ev.itemId = itemId;
        net.BroadcastItemEvent(ev);
        if (outItem != nullptr) {
            *outItem = (s32) itemId;
        }
        SPDLOG_INFO("[NetPuppet] Boo: slot {} stole item {} from slot {}", thiefSlot, itemId, victim);
        return 0;
    }
    return -1;
}

// The window's item was taken elsewhere. Reset it the way vanilla's own steal
// path does (flag 1 = "just got an item", type 0, no held copy), then make
// sure nothing of that type is still orbiting the kart. Only ever called for
// karts this machine simulates.
void NetPuppet::ClearLocalItem(int pid, uint8_t itemId) {
    if (pid < 0 || pid >= NUM_PLAYERS) {
        return;
    }
    const s32 window = gItemWindowObjectByPlayerId[pid];
    if (window >= 0) {
        ItemWindowObjects* win = (ItemWindowObjects*) &gObjectList[window];
        func_800722A4(window, 1);
        win->currentItem = ITEM_NONE;
        gObjectList[window].type = 0;
        win->textureListIndex = 0;
        win->unk_0A2 = ITEM_NONE;
        gPlayers[pid].currentItemCopy = ITEM_NONE;
        if (func_80072320(window, 2)) {
            func_800722CC(window, 2);
            gObjectList[window].animationTimer = 0;
        }
    }
    // Safety: an item that already left the window became an actor. Destroy the
    // held copy so the stolen item cannot also be thrown. destroy_destructable
    // _actor takes a bunch/triple parent's children down with it.
    const size_t n = CM_GetActorSize();
    for (size_t i = 0; i < n; i++) {
        struct Actor* a = CM_GetActor(i);
        if (a == nullptr || a->flags == 0 || OwnerPid(a) != pid) {
            continue;
        }
        if (NetItemForActor(a->type) == itemId && HeldLike(a->type, a->state)) {
            destroy_destructable_actor(a);
        }
    }
}

    // P4: a puppeted kart whose driver left becomes an engine AI kart again.
    // Only ever called on the host (it owns the field); the row is already free
    // in the roster, so the filler seamer picks the kart up on its next pass and
    // every guest keeps puppeting the same playerId - the switch is invisible on
    // their screens, and the driver can rejoin into his own kart.
bool NetPuppet::HandLostKartToAI(int8_t pid, uint8_t slot) {
    if (pid <= 0 || pid >= NUM_PLAYERS || slot >= kMaxPlayers) {
        return false;
    }
    Player* pl = &gPlayers[pid];
    if (!(pl->type & PLAYER_EXISTS)) {
        return false; // no kart on that row this frame: caller retries
    }
    // The adopted kart must not keep a phantom item: its window was mirrored
    // from the departed driver's snapshots, and vanilla CPU item strategy reads
    // the window as its own. Drop the held copy exactly like the hand-off seam.
    const uint8_t held = (uint8_t) (pl->currentItemCopy & 0xFF);
    if (held != ITEM_NONE) {
        ClearLocalItem(pid, held);
        EventPayload stow{};
        stow.type = (uint8_t) ItemEvent::Stow;
        stow.slot = slot;
        stow.itemId = held;
        stow.targetSlot = kNoSlot;
        NetSession::Instance().BroadcastItemEvent(stow);
    }
    mSlotKnownItem[slot] = ITEM_NONE;
    // PLAYER_CPU is the AI flag: its physics and path following already run for
    // every PLAYER_EXISTS kart, and everything human-facing gates on
    // (PLAYER_HUMAN && !PLAYER_CPU). Clearing the puppet bit restores local
    // ownership for the item emitters and the thunder bolt.
    pl->type = (uint16_t) ((pl->type | PLAYER_CPU) & ~PLAYER_HUMAN);
    if (pl->effects & BOO_EFFECT) {
        pl->effects &= ~(uint32_t) BOO_EFFECT; // its fade was driven by snapshots
        pl->alpha = ALPHA_MAX;
        gPlayerOtherScreensAlpha[pid] = ALPHA_MAX;
    }
    if (pid < 32) {
        sPuppetMask &= ~(1u << pid);
    }
    mPlayerOfSlot[slot] = -1;
    mHasTarget[slot] = false;
    SPDLOG_INFO("[NetPuppet] driver of slot {} left: kart {} handed back to the AI", slot, (int) pid);
    return true;
}

// Same removal, but for a kart this machine only puppeteers: drop the replica
// actors, never report a Stow (the theft is already the authoritative message).
void NetPuppet::ClearReplicaActors(int pid, uint8_t itemId) {
    DropHeldActorsOf(pid, itemId);
}

// Wipe every held-state actor of itemId owned by pid from the actor list.
// Shared by the Boo theft's replica cleanup and the mid-race handoff (whose
// held item is re-granted into the joiner's window, so our copy must go).
static void DropHeldActorsOf(int pid, uint8_t itemId) {
    const size_t n = CM_GetActorSize();
    for (size_t i = 0; i < n; i++) {
        struct Actor* a = CM_GetActor(i);
        if (a == nullptr || a->flags == 0 || OwnerPid(a) != pid) {
            continue;
        }
        if (NetItemForActor(a->type) == itemId && HeldLike(a->type, a->state)) {
            destroy_actor(a);
        }
    }
}

// Apply one replicated item event on a machine that does NOT own the item.
void NetPuppet::ApplyRemoteItems(NetSession& net) {
    RemoteItemEvent item{};
    sApplyingRemoteEvents = true; // our own destroys here must not echo back
    struct ClearFlag {
        ~ClearFlag() {
            sApplyingRemoteEvents = false;
        }
    } clearFlag;
    while (net.ConsumeItemEvent(item)) {
        const EventPayload& ev = item.ev;
        const int8_t pid = PlayerIdForSlot(ev.slot, net.LocalSlot());
        if (ev.type == (uint8_t) ItemEvent::BattleHit) {
            // v26 hit feed. The relayed echo of our own emit carries our localSlot
            // in `extra`; skip it so one hit counts/shows once. The relay already
            // fixed attacker/victim slots, players included.
            if (ev.extra == (int32_t) net.LocalSlot()) {
                continue;
            }
            if (!HitPairOpen(ev.itemId, ev.slot, ev.targetSlot)) {
                continue; // duplicate detection of the same contact
            }
            HitPairMark(ev.itemId, ev.slot, ev.targetSlot);
            const int8_t victimPid = PlayerIdForSlot(ev.targetSlot, net.LocalSlot());
            if (victimPid >= 0 && victimPid < NUM_PLAYERS && NetLocalDrivesPlayer(victimPid) &&
                (gPlayers[victimPid].effects & (STAR_EFFECT | BOO_EFFECT))) {
                continue;
            }
            ApplyBattleHit(net, ev.slot, ev.targetSlot, ev.itemId);
            if (net.IsBattleMode()) {
                // Bugfix round 2: the ATTACKER's machine may have detected the
                // combat contact on its puppet replica first (PruneItemsInsidePuppets)
                // and consumed the shell before the victim's own collision could
                // resolve -> victim kan no trigger. Dedupe against that machine's
                // own detection with the shared per-cause window and raise the
                // vanilla trigger on OUR local victim kart on receipt so it
                // tumbles and pops a balloon.
                const s32 hitTrigger = BattleHitTrigger(ev.itemId);
                if (hitTrigger != 0 && victimPid >= 0 && victimPid < NUM_PLAYERS &&
                    NetLocalDrivesPlayer(victimPid) && !(gPlayers[victimPid].triggers & hitTrigger)) {
                    gPlayers[victimPid].triggers |= hitTrigger;
                    if (NetBattleDebugEnabled()) {
                        char line[160];
                        snprintf(line, sizeof(line), "battle hit recv -> trigger pid=%d slot=%d cause=%d trig=%d",
                                 (int) victimPid, (int) ev.targetSlot, (int) ev.itemId, (int) hitTrigger);
                        NetBattleLog(line);
                    }
                }
            }
            continue;
        }
        if (ev.type == (uint8_t) ItemEvent::KartBump) {
            // A peer confirmed a contact this machine may not have even seen (its
            // pose for the far kart was a few frames off). Raise the bump on every
            // kart in the pair that THIS machine drives - in a two-machine classic
            // race that is exactly one kart, the receiver's own - and never write a
            // position: the pose stays the snapshot's business (race_logic.c:1153).
            // Both screens then agree on WHEN the hit happened, which is the whole
            // fix for "I hit him and he didn't react".
            //
            // The shared window does double duty here: a pair already marked (by our
            // own emit, or by applying the peer's report) is closed, so our echo of
            // our own event, a duplicate report, or the replay in both directions
            // cannot produce a second bump animation or a second sound.
            const uint8_t slotA = ev.slot;
            const uint8_t slotB = ev.targetSlot;
            const int8_t pidA = PlayerIdForSlot(slotA, net.LocalSlot());
            const int8_t pidB = PlayerIdForSlot(slotB, net.LocalSlot());
            if (NetLocalDrivesPlayer(pidA) || NetLocalDrivesPlayer(pidB)) {
                if (!BumpPairOpen(slotA, slotB)) {
                    continue; // already fired/applied for this pair this window
                }
                BumpPairMark(slotA, slotB);
                for (const int8_t pid2 : { pidA, pidB }) {
                    if (pid2 >= 0 && pid2 < NUM_PLAYERS && NetLocalDrivesPlayer(pid2)) {
                        gPlayers[pid2].effects |= 0x8000; // the local bump trigger
                        func_800C9060(pid2, 0x19008001U); // the local bump sfx
                    }
                }
                if (CVarGetInteger("gNetPuppetDebug", 0) != 0) {
                    SPDLOG_WARN("[KartBump] applied (slots {}+{}, emit tick {})", (int) slotA, (int) slotB,
                                (int) ev.extra);
                }
            }
            continue;
        }
        if (ev.type == (uint8_t) ItemEvent::Consume) {
            // The echo filter below must not apply: the owner is exactly who
            // must remove its copy. But skip our own emission (origin tag):
            // our copy is already mid-death-animation; re-entering would
            // destroy_actor it and cut that animation short. targetSlot is the
            // EMITTER's slot (see BroadcastFreeConsume), so this stays correct
            // under full host authority: a Consume the host emits for OUR kart
            // carries the HOST's slot, so we are not filtered and the replica of
            // our own puppet's item is cleaned up here as intended. (Checked at
            // the emit site: an owner-driven predicate here would wrongly re-
            // apply our own echo when we report a PUPPET's dying replica.)
            if (ev.targetSlot == net.LocalSlot()) {
                continue;
            }
            ConsumeFreeItem(ev);
            continue;
        }
        if (ev.type == (uint8_t) ItemEvent::BooSteal) {
            // Emitted by the thief (slot field = thief, targetSlot = victim),
            // so the echo filter below must not apply. Every machine moves
            // the mirrored window item thief<-victim; the victim's machine
            // resets its real window. Unpressed items exist only in the
            // window (no actor yet), so the replica clear is a rare-race
            // safety: the victim pressed the button between the pick and the
            // theft arriving, and the item is consumed by the theft either
            // way (the press SFX plays, the item does not survive).
            const uint8_t localSlot = net.LocalSlot();
            const uint8_t prevLocalItem = mSlotKnownItem[localSlot];
            if (ev.slot < kMaxPlayers && ev.targetSlot < kMaxPlayers) {
                mSlotKnownItem[ev.slot] = ev.itemId;
                mSlotKnownItem[ev.targetSlot] = ITEM_NONE;
            }
            const int8_t victim = PlayerIdForSlot(ev.targetSlot, net.LocalSlot());
            if (NetLocalDrivesPlayer(victim)) {
                ClearLocalItem(victim, ev.itemId);
            } else {
                ClearReplicaActors(victim, ev.itemId);
            }
            // Full host authority: when OUR puppet kart is the thief or the victim,
            // nothing else will move its HUD window. The snapshot mirror in
            // UpdatePuppets cannot fire for this either, because the bookkeeping
            // above already set mSlotKnownItem[localSlot] to the post-theft value,
            // so the host's next snapshot reads as "unchanged". ev.itemId is the
            // stolen item (victim's old = thief's new), so both directions are
            // fully described by it plus what we held a moment ago.
            if (net.GetRole() == Role::Client && net.ClientServerRace() &&
                (ev.slot == localSlot || ev.targetSlot == localSlot)) {
                if (prevLocalItem != ITEM_NONE) {
                    ClearLocalItem(0, prevLocalItem);
                }
                if (ev.slot == localSlot && ev.itemId != ITEM_NONE) {
                    func_8007ABFC(0, (s32) ev.itemId);
                }
            }
            continue;
        }
        if (ev.type == (uint8_t) ItemEvent::Hit) {
            // Emitted by the *victim's* machine, so the echo filter below must
            // not apply: this is exactly the event the owner waits for. Other
            // machines resolve nothing (no held actor for that pid).
            ConsumeHeldItem(ev, pid);
            continue;
        }
        if (ev.type == (uint8_t) ItemEvent::Stow) {
            // The owner consumed a held item that never went free (it died on
            // someone else's machine). Drop our replica without reporting it
            // back, which destroy_destructable_actor would do.
            if (NetLocalDrivesPlayer(pid)) {
                continue; // originator, or its own echo
            }
            struct Actor* rep = FindItemActor(pid, ev.itemId, ev.targetSlot);
            if (rep != nullptr) {
                destroy_actor(rep);
            }
            continue;
        }
        if (NetLocalDrivesPlayer(pid)) {
            continue; // echo of an entity this machine already spawned itself
        }
        if (ev.type == (uint8_t) ItemEvent::Equip) {
            SpawnHeldReplica(ev.itemId, pid);
            continue;
        }
        if (ev.type != (uint8_t) ItemEvent::Use) {
            continue; // unknown event kind
        }
        if (ev.itemId == (uint8_t) NetItem::Thunderbolt) {
            // Instantaneous effect with no actor: strike every kart this
            // machine simulates (never a puppet: its owner strikes itself on
            // receipt of the same event, and the slowdown is simulated
            // there). Mirrors use_thunder_item on the emitter's machine.
            func_8009E5BC();
            for (s32 i = 0; i < NUM_PLAYERS; i++) {
                if (i != pid && NetLocalDrivesPlayer(i)) {
                    gPlayers[i].triggers |= LIGHTNING_STRIKE_TRIGGER;
                }
            }
            continue;
        }
        if (ReleaseHeldReplica(ev, pid)) {
            continue; // the held replica flipped to free in place
        }
        s16 actorType;
        switch (ev.itemId) {
            case (uint8_t) NetItem::Banana:
                actorType = ACTOR_BANANA;
                break;
            case (uint8_t) NetItem::GreenShell:
                actorType = ACTOR_GREEN_SHELL;
                break;
            case (uint8_t) NetItem::RedShell:
                actorType = ACTOR_RED_SHELL;
                break;
            case (uint8_t) NetItem::BlueSpinyShell:
                actorType = ACTOR_RED_SHELL; // blue shells start as red, then flip type
                break;
            case (uint8_t) NetItem::FakeItemBox:
                actorType = ACTOR_FAKE_ITEM_BOX;
                break;
            default:
                continue; // item we do not replicate (yet)
        }

        Vec3f pos = { FromFix16(ev.x), FromFix16(ev.y), FromFix16(ev.z) };
        Vec3f vel = { FromFix16(ev.vx), FromFix16(ev.vy), FromFix16(ev.vz) };
        Vec3s rot = { 0, 0, 0 };
        const s16 index = add_actor_to_empty_slot(pos, rot, vel, actorType);
        if (index < 0) {
            continue; // actor list full; peer's item just doesn't appear here
        }
        struct Actor* actor = CM_GetActor((size_t) index);
        if (ev.itemId == (uint8_t) NetItem::BlueSpinyShell) {
            actor->type = ACTOR_BLUE_SPINY_SHELL;
        }
        // Claim the table slot for the freshly spawned actor: it starts in a
        // free state, and the recycled index's old entry may still say held,
        // which the watcher would otherwise report back to the peer.
        if ((size_t) index < mItemPrevState.size()) {
            mItemPrevState[(size_t) index] = actor->state;
        }
        if (actorType == ACTOR_BANANA) {
            struct BananaActor* b = (struct BananaActor*) actor;
            b->playerId = (s16) pid;
            b->state = DROPPED_BANANA;
            b->unk_04 = (s16) (ev.extra > 0 ? ev.extra : 0xB4);
        } else if (actorType == ACTOR_FAKE_ITEM_BOX) {
            // The vanilla release helper does state 1 + targetY = ground+8.66
            // (terrain probe under the spawn pos, which actor_init already ran)
            // + the 100-frame hit window. Using it here too keeps peer boxes
            // seated exactly like the thrower's copy instead of clipping.
            struct FakeItemBox* b = (struct FakeItemBox*) actor;
            b->playerId = (f32) pid;
            func_802A1064(b);
        } else {
            struct ShellActor* s = (struct ShellActor*) actor;
            s->playerId = (s16) pid;
            s->state = MOVING_SHELL;
            s->someTimer = 0x001E;
            // Register for expiry cleanup exactly like a local throw, or the
            // shell chases forever and leaks its unexpired-list slot.
            if (actor->type == ACTOR_BLUE_SPINY_SHELL) {
                add_blue_shell_in_unexpired_actor_list(index);
            } else if (actor->type == ACTOR_RED_SHELL) {
                add_red_shell_in_unexpired_actor_list(index);
            } else {
                add_green_shell_in_unexpired_actor_list(index);
            }
        }
    }
}

void NetPuppet::Reset() {
    mRacing = false;
    memset(mBattleGhostTransition, 0, sizeof(mBattleGhostTransition));
    mBattlePartsKnown = false;
    mBattleDone = false;
    mBattleElimCount = 0;
    memset(mBattlePart, 0, sizeof(mBattlePart));
    memset(mBattleElimDone, 0, sizeof(mBattleElimDone));
    memset(mBattleElimOrder, 0, sizeof(mBattleElimOrder));
    memset(sBattleAliveCentiseconds, 0, sizeof(sBattleAliveCentiseconds));
    mCeremonyActive = false;
    mCeremonyFrames = 0;
    mCeremonySeen = false;
    mCeremonyExiting = false;
    mPendingHandoff = false;
    mHandoffPlaced = false;
    mHandoffWasGated = false;
    mHandoffSawPreRace = false;
    mHandoffReleased = false;
    memset(&mHandoff, 0, sizeof(mHandoff));
    mHostPaused = false;
    sPuppetMask = 0;
    mItemPrevState.clear();
    memset(mAdoptCountdown, 0, sizeof(mAdoptCountdown));
    memset(mSlotWasUsed, 0, sizeof(mSlotWasUsed));
    NetSession::Instance().SetStateProvider(nullptr);
    NetSession::Instance().SetFillerProvider(nullptr);
    NetSession::Instance().SetRankProvider(nullptr);
    NetSession::Instance().SetInputProvider(nullptr);
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        if (mNameTag[slot] != nullptr) {
            if (LiveTag(mNameTag[slot]) != nullptr) {
                mNameTag[slot]->bPendingDestroy = true; // GC reclaims it this frame
            }
            mNameTag[slot] = nullptr;
        }
        if (mPlayerOfSlot[slot] < 0) {
            continue;
        }
        gPlayers[mPlayerOfSlot[slot]].type = PLAYER_INACTIVE;
    }
    memset(mPlayerOfSlot, -1, sizeof(mPlayerOfSlot));
    memset(mHasTarget, 0, sizeof(mHasTarget));
    memset(mHasPrevTarget, 0, sizeof(mHasPrevTarget));
}

} // namespace SK::Net
