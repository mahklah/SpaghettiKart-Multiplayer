#pragma once

// Wire format for SpaghettiKart LAN multiplayer.
//
// Every frame on the wire is:  'S' 'K' <u8 type> <u16 length LE> <payload>
//
// Payloads are serialized explicitly (never memcpy'd structs) and everything
// numeric crosses the wire as little-endian integers or 16.16 fixed point, so
// floats are never reinterpreted across platforms and struct padding can never
// leak into a packet.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// ultra64.h (pulled in by every game header) #defines u8/u16/u32, which would
// mangle the stream methods below. Push them aside for this header's body.
#pragma push_macro("u8")
#pragma push_macro("u16")
#pragma push_macro("u32")
#undef u8
#undef u16
#undef u32

namespace SK::Net {

constexpr uint16_t kDefaultPort = 23516;
// v25: net Battle - StatePayload balloons/balloonStatus/battleAlpha + flags2
// ghost bits, BattleOver/BattleGhost packets, HandoffPayload balloon seeding.
// v26: Battle hit feed - ItemEvent::BattleHit reuses EventPayload in the
// existing relayed Event stream (slot = attacker, targetSlot = victim,
// itemId = cause NetItem or kBattleHitStar/kBattleHitGhostBomb, extra = emitter
// localSlot as echo-origin tag); no packet type change.
// v27: the legacy battleHitLog byte rides on LobbyPayload + StartPayload. The
// hit feed is always enabled; this byte is now ignored for compatibility.
// v28: flags2 bit7 marks a harmless post-detonation ghost. Bit2 remains the
// active, harmful ghost bomb; the two states must not share a wire bit.
// v29: StatePayload.battleEffect mirrors the vertical-tumble/explosion-crash
// effect used by the ghost-bomb hit reaction so peers show the same launch.
// v30: BattleOverPayload carries per-slot hit counts and time-alive centiseconds
// so result cards show the same stats on every machine.
// v31: BattleOverPayload also carries remaining balloons for each result card.
// v32: mixed Grand Prix entries carry Battle timer and result-entry metadata.
// v33: GP results carry per-character lap times and Battle statistics.
// v34: single-simulation wire format; retired the alternate simulation path.
// v35: Grand Prix results replicate the remaining time until the next track for
// the results-screen countdown on clients as well as the host.
// v36: LobbyPayload carries the host's Grand Prix map sequence for lobby display.
// v37: WelcomePayload carries the server game version for the multiplayer menu.
// v38: Host item allow/guard rules and award notifications.
// v39: Start slot masks use 16 bits so 12 lobby slots can be represented.
// v40: Item rules use Ban/Limit modes; Limit retains value 1 and Ban uses value 2.
// v41: StatePayload carries the owner's completed-lap total for the live overlay.
constexpr uint8_t kProtocolVersion = 41;
// v27 Battle win ceremony (Bugfix round 5): after the host's BattleOver the
// race scene waits kBattleWinLeadMs, shows the big "X WINS" banner for
// kBattleWinShowMs, waits kBattleWinTailMs more, then returns to the menu.
// Pure helpers so the window math is pinned in net_selfcheck.
constexpr uint64_t kBattleWinLeadMs = 2500;
constexpr uint64_t kBattleWinShowMs = 3500;
constexpr uint64_t kBattleWinTailMs = 2500;
inline bool BattleWinBannerWindow(uint64_t elapsedMs) {
    return elapsedMs >= kBattleWinLeadMs && elapsedMs < kBattleWinLeadMs + kBattleWinShowMs;
}
inline bool BattleWinExitWindow(uint64_t elapsedMs) {
    return elapsedMs >= kBattleWinLeadMs + kBattleWinShowMs + kBattleWinTailMs;
}
// Battle hit cause codes beyond the NetItem ids (10 = star, 12 = ghost bomb,
// 13 = hard kart bump spinout; 11 is Boo in NetItem so the gaps stay readable
// next to it).
constexpr uint8_t kBattleEffectVerticalTumble = 1u;
constexpr uint8_t kBattleHitStar = 10;
constexpr uint8_t kBattleHitGhostBomb = 12;
constexpr uint8_t kBattleHitBump = 13;
constexpr uint8_t kMaxKartVariants = 12;
constexpr uint8_t kMaxPlayers = 8; // current engine limit: PLAYER_ONE..PLAYER_EIGHT
constexpr uint8_t kMaxGpTracks = 8;
constexpr uint8_t kMaxItemRules = 16;

inline bool ReconnectWindowExpired(uint64_t startedMs, uint64_t nowMs, uint64_t windowMs) {
    return startedMs != 0 && nowMs >= startedMs && nowMs - startedMs >= windowMs;
}

// Netplay uses the engine's nominal 30 Hz outer-loop cadence: two logic ticks per
// iteration gives 60 logic steps/s. Interpolation can submit multiple presents per
// outer iteration, so presented FPS is not the logic rate and must not change it.
// ponytail: nominal cadence is not a wall-clock fixed-step guarantee under overload;
// upgrade to a time-based accumulator if slow machines must maintain logic speed.
constexpr uint32_t kNetOuterLoopFps = 30;
constexpr int kNetTicksPerOuterLoop = 2;
constexpr uint32_t kNetLogicStepsPerSec = kNetOuterLoopFps * (uint32_t) kNetTicksPerOuterLoop;
static_assert(kNetLogicStepsPerSec == 60, "netplay must preserve 60 logic steps/s");
constexpr uint8_t kNumCharacters = 8; // base Mario..Bowser identities
struct KartVariant {
    uint8_t baseCharacter;
    const char* name;
    uint8_t color[3];
};
inline constexpr KartVariant kKartVariants[kMaxKartVariants] = {
    { 0, "Mario", { 242, 71, 64 } },
    { 1, "Luigi", { 77, 217, 107 } },
    { 2, "Yoshi", { 154, 237, 96 } },
    { 3, "Toad", { 107, 158, 255 } },
    { 4, "D.k.", { 199, 133, 71 } },
    { 5, "Wario", { 250, 217, 71 } },
    { 6, "Peach", { 255, 173, 209 } },
    { 7, "Bowser", { 255, 158, 46 } },
    { 0, "Mario2", { 150, 35, 32 } },
    { 1, "Luigi2", { 35, 120, 55 } },
    { 2, "Yoshi2", { 110, 150, 45 } },
    { 3, "Toad2", { 65, 100, 175 } },
};
inline constexpr uint8_t BaseCharacter(uint8_t variant) {
    return variant < kMaxKartVariants ? kKartVariants[variant].baseCharacter : 0;
}
inline constexpr uint8_t VariantIndex(uint8_t baseCharacter, uint8_t duplicate = 0) {
    uint8_t seen = 0;
    for (uint8_t variant = 0; variant < kMaxKartVariants; variant++) {
        if (kKartVariants[variant].baseCharacter == baseCharacter) {
            if (seen == duplicate) {
                return variant;
            }
            seen++;
        }
    }
    return 0;
}
constexpr size_t kMaxNameLen = 16; // includes null terminator
constexpr size_t kGameVersionLen = 32; // includes null terminator

// Display names in engine order (gCharacterSelections indices): the single
// source for the lobby combo, the takeover list and the race overlay.
inline constexpr const char* kCharacterNames[kNumCharacters] = { "Mario", "Luigi", "Yoshi",      "Toad",
                                                                 "D.k.", "Wario", "Peach",      "Bowser" };
// Identity colors (0-255 RGB) for the same order - the "Mario is red, Luigi is
// green" mapping the overlay paints names and score rows with. There is no
// engine-side table to read (the colors live inside per-character kart
// palettes), so this is the one source. Tuned for a dark panel background:
// bright enough for the darker identities (D.k.'s brown), no two alike at a
// glance (Yoshi sits clearly lighter than Luigi, Wario clearly purer than
// D.k.'s yellow-browns).
inline constexpr uint8_t kCharacterColors[kNumCharacters][3] = {
    { 242, 71, 64 },  // Mario - red
    { 77, 217, 107 }, // Luigi - green
    { 154, 237, 96 }, // Yoshi - yellow-green
    { 107, 158, 255 },// Toad - blue
    { 199, 133, 71 }, // D.k. - brown
    { 250, 217, 71 }, // Wario - yellow
    { 255, 173, 209 },// Peach - pink
    { 255, 158, 46 }, // Bowser - orange
};
constexpr uint8_t kNoSlot = 0xFF;
constexpr uint8_t kNoRank = 0xFF; // StatePayload.rank when the host has no stamp yet

// Dense ranking from per-kart sort keys (kKeyAbsent = kart not on this field;
// ties break on lower index). The HOST keys by race progress, a CLIENT keys by
// the host's stamps with unstamped karts sunk below every stamped one - both
// produce a permutation of 0..n-1 into outRanks, never two karts in one place.
constexpr int kKeyAbsent = 1 << 30;
// KartBump (Phase C): "fire for pair (a,b) at tick T unless already fired for that
// pair this window" - both machines judge a contact on their own poses and each
// reports it, so without this the owner applies two visuals and two sounds for one
// impact. The window swallows the machines' different tick counters (they can see
// the same contact a few frames apart) and expires fast enough that a second real
// bump seconds later is never swallowed.
//
// ponytail: a pure time window is a heuristic, not a contact identity - a pair
// that grinds together for longer than the window re-fires. Accepted: the cost of
// a duplicate visual is one animation on one kart, and the alternative (tracking
// contact begin/end state across the wire) is a state machine for a cosmetic.
constexpr int32_t kBumpWindowTicks = 30;
// Caller owns the state so the rule is referentially transparent and pinnable in
// net_selfcheck without a session (the NormalizeRanks precedent).
inline bool KartBumpWindowOpen(const int32_t lastFire[8][8], uint8_t a, uint8_t b, int32_t tick) {
    // A kart cannot bump itself, and out-of-range slots are junk from the wire.
    if (a >= 8 || b >= 8 || a == b) {
        return false;
    }
    if (a > b) {
        const uint8_t t = a;
        a = b;
        b = t;
    }
    const int32_t last = lastFire[a][b];
    if (last == kKeyAbsent) {
        return true; // never fired for this pair
    }
    // Negative elapsed means the tick counter wrapped (or belongs to another
    // window/race): treat as expired, never as "recently".
    const int32_t since = tick - last;
    return since >= kBumpWindowTicks || since < 0;
}
inline void NormalizeRanks(const int keys[kMaxPlayers], uint8_t outRanks[kMaxPlayers]) {
    uint8_t live = 0;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        live += keys[i] != kKeyAbsent;
    }
    for (uint8_t a = 0; a < kMaxPlayers; a++) {
        outRanks[a] = kNoRank;
        if (keys[a] == kKeyAbsent) {
            continue;
        }
        uint8_t ahead = 0;
        for (uint8_t b = 0; b < kMaxPlayers; b++) {
            if (b == a || keys[b] == kKeyAbsent) {
                continue;
            }
            if (keys[b] < keys[a] || (keys[b] == keys[a] && b < a)) {
                ahead++;
            }
        }
        outRanks[a] = ahead < live ? ahead : (uint8_t) (live - 1);
    }
}

// FREEZE THE FINISHERS. A kart that crossed the line is DONE: its place was
// decided the moment it arrived and must stop moving. Without this the HUD's
// 1st/2nd/3rd badge keeps shuffling after a driver finishes, because both sides
// re-derive every rank from live progress each frame and a finished kart - now
// CPU-driven - keeps accruing progress (owner: "after passing the finish line,
// do not change the rank in the bottom left anymore").
//
// Each finisher is pinned to its arrival index, the very number the "Finished"
// board already promised, so the two can never disagree. The karts still out
// there keep their relative order and move up into the places nobody claimed, so
// the result stays a dense permutation for the engine's rank arrays and its
// position LUT. In place over ranks[] (already a permutation from NormalizeRanks
// or PlaceAtHostRanks); characterOf[] is gPlayers[].characterId per playerId.
inline void PlaceFinishers(const uint8_t* finishCharByIndex, uint8_t nFinish, const bool present[kMaxPlayers],
                           const int characterOf[kMaxPlayers], uint8_t ranks[kMaxPlayers]) {
    if (nFinish == 0) {
        return;
    }
    bool claimed[kMaxPlayers] = {};
    bool pinned[kMaxPlayers] = {};
    // Claim in arrival order, so a duplicate character cannot take one place twice.
    for (uint8_t i = 0; i < nFinish && i < kMaxPlayers; i++) {
        for (uint8_t pid = 0; pid < kMaxPlayers; pid++) {
            if (!present[pid] || pinned[pid] || claimed[i] || ranks[pid] == kNoRank) {
                continue;
            }
            if (characterOf[pid] != (int) finishCharByIndex[i]) {
                continue;
            }
            ranks[pid] = i;
            claimed[i] = true;
            pinned[pid] = true;
            break;
        }
    }
    // Survivors fill the unclaimed places, best progress first: gather them in
    // rank order, then hand out free places in that order.
    uint8_t survivors[kMaxPlayers];
    uint8_t nSurvivors = 0;
    for (uint8_t wantRank = 0; wantRank < kMaxPlayers; wantRank++) {
        for (uint8_t pid = 0; pid < kMaxPlayers; pid++) {
            if (present[pid] && !pinned[pid] && ranks[pid] == wantRank) {
                survivors[nSurvivors++] = pid;
            }
        }
    }
    uint8_t next = 0;
    for (uint8_t place = 0; place < kMaxPlayers && next < nSurvivors; place++) {
        if (claimed[place]) {
            continue;
        }
        ranks[survivors[next++]] = place;
    }
}

// CLIENT placement of the host's authoritative ranks: a kart sits at EXACTLY
// the rank the host stamped for its row - NO renumbering. Dense normalisation
// over a client's locally-live karts is wrong: right after a mid-race rejoin
// only the client's own kart has spawned (the puppets for the other rows land a
// moment later), so a dense rank squeezes "3rd of 4" down to "0th of 1" and the
// joiner is shown FIRST while the host already calls it LAST (owner LAN log
// 2026-11-27, client line `engine[0] stamped[3]`). A kart with no stamp yet -
// a row whose State packets have not arrived - takes the highest rank nobody
// else holds (unknown sinks, never leads), so the output stays a permutation.
inline void PlaceAtHostRanks(const uint8_t stamped[kMaxPlayers], const bool present[kMaxPlayers],
                             uint8_t outRanks[kMaxPlayers]) {
    bool used[kMaxPlayers] = { false };
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        outRanks[i] = kNoRank;
        if (present[i] && stamped[i] < kMaxPlayers && !used[stamped[i]]) {
            outRanks[i] = stamped[i];
            used[stamped[i]] = true;
        }
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (!present[i] || outRanks[i] != kNoRank) {
            continue;
        }
        for (int r = kMaxPlayers - 1; r >= 0; r--) {
            if (!used[r]) {
                outRanks[i] = (uint8_t) r;
                used[r] = true;
                break;
            }
        }
    }
}
constexpr size_t kHeaderSize = 5;

enum class PacketType : uint8_t {
    Hello = 1,  // client -> host: name, protocol version, modset hash
    Welcome = 2, // host -> client: assigned slot
    Lobby = 3,  // host -> all: authoritative roster/ready/track state
    Start = 4,  // host -> all: race begins (mode, track, shared seed)
    State = 5,  // all -> host -> all: per-player kart snapshot (~30 Hz)
    Event = 6,  // item pickup/use/hit (host authoritative, relayed)
    Result = 7, // host -> all: one race's finish order, per character (v13)
    Ready = 8,  // client -> host: ready flag
    Select = 9, // client -> host: character selection
    Bye = 10, // client -> host: voluntary exit (Leave), with reason for the log
    Pause = 11, // host -> all: race paused/unpaused (clients cannot pause alone)
    Handoff = 12, // host -> joiner: the CPU kart this client now drives (mid-race join)
    Takeover = 13, // spectator -> host: "give me the kart on that grid row"
    GpStart = 14, // host -> all: a Grand Prix begins (map list + points table)
    GpOver = 15,  // host -> all: the GP ended (final totals -> podium/scoreboard)
    GpClose = 16, // host -> all: first kart finished, closing timer running
    GpFinish = 17, // host -> all: one more kart crossed the line
    Rename = 19, // client -> host: rename this slot (lobby name edit). The host
                 // updates the slot's roster name and rebroadcasts the Lobby, so
                 // every machine sees the new name without a rejoin.
    BattleOver = 20, // host -> all: net Battle decided (winner slot + elimination order)
    BattleGhost = 21, // all -> host -> all: ghost-bomb kart reset/left (slot)
    BattleTimer = 22, // host -> all: Battle match timer started or replayed
};

enum class GameMode : uint8_t { GrandPrix = 0, Battle = 1 };

enum class ItemEvent : uint8_t {
    Pickup = 1, // player received an item (host decides item id, broadcasts)
    Use = 2,    // entity became free (shell fired, banana dropped); receivers
                // flip their held replica of the owner's item to the free
                // state (or spawn one when the replica is already gone)
    Hit = 3,    // a victim collided with a puppet's held-item replica; the
                // owner machine destroys the real item so it cannot hit twice
    Equip = 4,  // item picked up / actor attached (also triple parents and
                // bunches, reported once per pickup); receivers spawn a
                // held-state replica that follows the puppet kart
    Stow = 5,   // held item destroyed without ever being released (hit on a
                // third machine, fell off course); receivers remove their
                // held replica. Parent actors self-heal and never Stow.
    BooSteal = 6, // a rolled Boo picked victim slot (targetSlot) and stole
                  // itemId from them. Victim machine clears its real item
                  // window + held actor and Stow-broadcasts; everyone updates
                  // their known-item mirror.
    Consume = 7,  // a FREE replica (ground banana, rolling shell, placed box)
                  // owned by slot was destroyed on the emitter's machine; every
                  // machine kills its own copy nearest to the impact position.
                  // Without this the owner's real item survives forever and
                  // third peers keep a ghost (v8).
    KartBump = 8, // two karts touched. slot = emitter, targetSlot = the other kart,
                  // extra = emitter's logic tick when it confirmed the overlap.
                  // Receivers that own the other kart apply the bump ONCE (the
                  // bump visual + sound); no position is ever written - see
                  // race_logic.c:1153 and ApplyRemoteBumps. This is the fix for
                  // "I hit him and he didn't react": previously each machine
                  // judged the contact on its own pose and the other kart's
                  // reaction never crossed the wire.
    BattleHit = 9, // v26 Battle hit feed: the victim's owner machine (which
                   // resolves Battle damage) announces one landed hit so every
                   // peer can show "X hit Y with <cause>" and bump its hit
                   // counters. slot = attacker, targetSlot = victim, itemId =
                   // cause (NetItem id, kBattleHitStar, kBattleHitGhostBomb),
                   // extra = emitter's localSlot (echo-origin tag so the sender
                   // ignores its own relayed echo). No gameplay change: damage
                   // is still resolved locally on the owner machine.
    Award = 10, // owner-local item award; peers record cooldown time on receipt
};

// Wire ids for replicated item entities; values match the game's ITEMS enum.
// Separate enum so the protocol stays testable without game headers.
enum class NetItem : uint8_t {
    Banana = 1,
    BananaBunch = 2,
    GreenShell = 3,
    TripleGreenShell = 4,
    RedShell = 5,
    TripleRedShell = 6,
    BlueSpinyShell = 7,
    Thunderbolt = 8,
    FakeItemBox = 9,
    Boo = 11, // 0x0B: matches ITEM_BOO; ITEM_STAR (10) has no wire id (flags bit)
};

// ---------------------------------------------------------------- conversion

inline int32_t ToFix16(float v) { return (int32_t) lroundf(v * 65536.0f); }
inline float FromFix16(int32_t v) { return (float) v * (1.0f / 65536.0f); }
// Binary angles, same convention as the rest of the engine (0..2pi = 0..65535)
inline uint16_t ToBinaryAngle(float degrees) { return (uint16_t)(degrees * (65536.0f / 360.0f)); }
inline float FromBinaryAngle(uint16_t angle) { return (float) angle * (360.0f / 65536.0f); }

// The engine's field of view is VERTICAL: guPerspectiveF(..., fovy, aspect, ...)
// scales tan(fovy/2) by the aspect to get the horizontal extent. So a target at
// horizontal half-angle `horizHalfDeg` needs vertical FOV
// 2*atan(tan(horizHalf)/aspect) to sit inside the frame. Getting the aspect
// direction backwards is silent and makes the view open the wrong way, hence the
// self-check in tests/net_selfcheck.cpp.
inline float VerticalFovForHorizontalHalfAngle(float horizHalfDeg, float aspect) {
    const float kPi = 3.14159265358979f;
    if (aspect <= 0.0f) {
        return 180.0f; // degenerate: treat as "everything is in frame"
    }
    return 2.0f * atanf(tanf(horizHalfDeg * (kPi / 180.0f)) / aspect) * (180.0f / kPi);
}
// Inverse: the horizontal half-angle a given vertical FOV actually covers.
inline float HorizontalHalfAngleForVerticalFov(float verticalFovDeg, float aspect) {
    const float kPi = 3.14159265358979f;
    return atanf(tanf(verticalFovDeg * 0.5f * (kPi / 180.0f)) * aspect) * (180.0f / kPi);
}

inline uint32_t Fnv1a(const char* s) {
    uint32_t h = 2166136261u;
    for (; *s; ++s) {
        h ^= (uint8_t) *s;
        h *= 16777619u;
    }
    return h;
}

// The four Battle arenas, by FNV-1a resource name. The host validates a
// StartBattle against this set so a stale lobby pick (e.g. a race track left
// selected after switching from Versus) can never launch a battle on a course
// that has no balloons or battle spawns. Unit-testable in net_selfcheck.
inline bool IsBattleArenaHash(uint32_t h) {
    return h == Fnv1a("mk:block_fort") || h == Fnv1a("mk:skyscraper") || h == Fnv1a("mk:double_deck") ||
           h == Fnv1a("mk:big_donut");
}

inline GameMode GameModeForTrack(uint32_t h) {
    return IsBattleArenaHash(h) ? GameMode::Battle : GameMode::GrandPrix;
}

// ------------------------------------------------------------------- streams

struct ByteWriter {
    std::vector<uint8_t> buf;

    void u8(uint8_t v) { buf.push_back(v); }
    void u16(uint16_t v) {
        buf.push_back((uint8_t) v);
        buf.push_back((uint8_t)(v >> 8));
    }
    void i16(int16_t v) { u16((uint16_t) v); }
    void u32(uint32_t v) {
        for (int i = 0; i < 4; i++) {
            buf.push_back((uint8_t)(v >> (8 * i)));
        }
    }
    void i32(int32_t v) { u32((uint32_t) v); }
    void str(const char* s, size_t len) {
        size_t l = strlen(s);
        if (l > len) {
            l = len;
        }
        size_t off = buf.size();
        buf.resize(off + len, 0);
        memcpy(buf.data() + off, s, l);
    }
};

struct ByteReader {
    const uint8_t* p;
    size_t n;
    size_t i = 0;
    bool ok = true;

    uint8_t u8() {
        if (i + 1 > n) {
            ok = false;
            return 0;
        }
        return p[i++];
    }
    uint16_t u16() {
        uint32_t a = u8(), b = u8();
        return (uint16_t)(a | (b << 8));
    }
    int16_t i16() { return (int16_t) u16(); }
    uint32_t u32() {
        uint32_t a = u8(), b = u8(), c = u8(), d = u8();
        return a | (b << 8) | (c << 16) | (d << 24);
    }
    int32_t i32() { return (int32_t) u32(); }
    void str(char* out, size_t len) {
        if (i + len > n) {
            ok = false;
            out[0] = 0;
            return;
        }
        memcpy(out, p + i, len);
        out[len - 1] = 0;
        i += len;
    }
};

// ------------------------------------------------------------------ payloads

struct HelloPayload {
    char name[kMaxNameLen];
    uint8_t protocol;
    uint32_t modsetHash;
};

struct WelcomePayload {
    uint8_t slot;      // assigned player slot, kNoSlot if rejected
    uint32_t modsetHash; // host echo, client double-checks
    // v10: connecting while a race is running admits the client as a
    // spectator (slot stays kNoSlot): it gets Lobby snapshots only, browses the
    // takeable grid, and picks a kart with Takeover. No race scene until then.
    uint8_t spectating;
    char version[kGameVersionLen]; // server game version for the multiplayer menu
};

struct LobbySlot {
    char name[kMaxNameLen];
    uint8_t slot;
    uint8_t ready;
    uint8_t character;
    uint8_t used;
    // v10: host-authoritative "a live AI kart is standing on this free row and
    // nobody has claimed it yet", so a spectator's Take-over list matches what
    // the host can actually hand over. Only meaningful while a race runs.
    uint8_t takeable;
};

enum class ItemRuleMode : uint8_t { Limit = 1, Ban = 2 };

// kartSeconds[0] is the shared per-kart cooldown. All slots are normalized to it.
// globalSeconds is a legacy wire/config field only; global cooldown was removed and it is ignored.
struct ItemRule {
    uint8_t itemId;
    uint8_t mode;
    uint16_t globalSeconds;
    uint16_t kartSeconds[kMaxPlayers];
    uint8_t rankMin;
    uint8_t rankMax;
    uint8_t rankWeight[kMaxPlayers];
};

struct LobbyPayload {
    uint8_t numSlots;
    uint8_t gameMode; // GameMode
    uint32_t trackId;
    uint8_t cpuCount; // host's current AI-opponent pick, so guests can display it
    // Legacy v27 field ignored: the hit feed is always enabled.
    uint8_t battleHitLog;
    // Host's Grand Prix map sequence for lobby display only. This does not
    // activate a GP; StartGrandPrix() remains the activation seam.
    uint8_t gpTrackCount;
    uint32_t gpTrackHashes[kMaxGpTracks];
    uint8_t itemRuleCount;
    ItemRule itemRules[kMaxItemRules];
    LobbySlot slots[kMaxPlayers];
};

struct StartPayload {
    uint8_t gameMode; // GameMode
    uint32_t trackId;
    uint32_t seed; // shared RNG seed: item boxes, battle spawns, CPU fill
    uint8_t cpuCount; // AI filler karts to spawn in unclaimed grid rows
    // Bitmask of lobby slots occupied when the race started. The grid layout
    // (which free rows got a filler kart) must be decided from THIS mask, not
    // from the live roster, or a player who joins mid-race would shift every
    // spare character and free-row answer behind it.
    uint16_t startMask;
    // Which Grand Prix race this Start arms; kNoSlot outside a Grand Prix. Riding
    // on the packet that arms EVERY race is what keeps the index honest on every
    // machine: it used to advance only on the host (AdvanceGpRace), so a client's
    // board was stuck reading "race 1/N" for the whole event, and a mid-session
    // joiner had nothing to learn it from at all.
    uint8_t gpRaceIndex;
    // v23 CC speed: host-chosen CC value (50..1000, tenths, 0 = unset -> 150).
    // The host owns this per race; every machine adopts it so the whole field
    // races at the same speed. Appended at the end so old aggregate initialisers
    // in the self-check stay valid.
    uint16_t ccSpeedTenths;
    // Legacy v27 field ignored: the hit feed is always enabled. Kept at the same
    // wire position for compatibility with existing Start payloads.
    uint8_t battleHitLog;
    // v32: configured Battle match duration in seconds; zero means 300.
    uint16_t battleSeconds;
    uint8_t itemRuleCount;
    ItemRule itemRules[kMaxItemRules];
};

struct StatePayload {
    uint8_t slot;
    uint8_t lap;
    uint8_t pathIndex;
    uint8_t flags; // bit0 drift, bit2 obj hit, bit3 low tumble, bit4 item hit, bit5 lightning, bit6 recovery, bit7 star
    uint8_t lightning;   // owner's unk_0B0 tick counter, clamped; bounds the flash while bit5 is set
    uint8_t size;        // player->size * 128 (1.0 -> 128); the thunderbolt shrink
    int16_t angX, angY, angZ;
    int32_t x, y, z;
    int32_t speed;
    uint16_t tumbleFrame; // 8.8 frame counter used by the kart tumble textures
    uint8_t flags2;     // bit0: BOO_EFFECT (invisible + intangible to items)
                        // v24: bit1 = owner's kartProps THROTTLE. The audio engine
                        // reads it every frame (func_800C5D04 / func_800C6108), and a
                        // puppet skips the movement path that sets it, so its engine
                        // voice never rose/stopped like a CPU kart's.
                        // v25 battle bits:
                        //   bit2 PLAYER_UNKNOWN_0x40 (ghost-bomb active: kart model
                        //        hidden, bomb sprite drawn, items blocked)
                        //   bit3 LOSE_BATTLE_EFFECT trigger (fade-out after last balloon)
                        //   bit4 BECOME_BOMB_EFFECT trigger (fade-in of the ghost bomb)
                        //   bit5 BECOME_INVISIBLE kartProp (particles cleared)
                        //   bit6 PLAYER_CINEMATIC_MODE (eliminated/out of the match)
                        // v28: bit7 harmless post-detonation ghost (translucent kart,
                        //        no bomb sprite and no bomb-vs-kart detonation)
    uint8_t windowItem; // NetItem id in the kart's item window (0 = empty). The
                        // window, not the actors, is the inventory between
                        // pickup and use - the Boo steal reads this mirror.
    // v11: race rank 0..7 (0 = leader). Guests send 0; THE HOST OVERWRITES this
    // byte on every State packet it forwards (and stamps its own + filler
    // packets at emit). v12: the stamp is the host's PROGRESS order (laps + lap
    // fraction via gCourseCompletionPercentByPlayerId), not the engine's
    // currentRank - the engine sorts by finish-line touch TIMESTAMPS, which
    // ranks a stalled/offline kart FIRST instead of last. Rank belongs to the
    // kart: whoever drives it, a kart a lap behind is LAST. kNoRank = unknown.
    uint8_t rank;
    // v18: the owner's slide/lean angle (player->unk_0C0, signed binary angle,
    // engine-clamped to +/-0x1C70 ~ +/-40 deg). This is the angle BETWEEN where
    // the kart points and where it is actually travelling, and it is the ONLY
    // input the render path has for sideways attitude: it rotates the kart body
    // (render_player.c spC0 = -rotation[1] - unk_0C0) and selects the lean
    // animation frames (:1207, :1280, :1342). A puppet runs no movement
    // integrator, so nothing ever wrote it and every network kart drew dead
    // ahead - "stiff as a board, no leaning, no side view when turning".
    // Mirroring the field (instead of recomputing it from interpolated
    // positions) reproduces the owner's look exactly and costs two bytes.
    int16_t lean;
    // v19: the owner's steering accumulator (player->unk_078). The camera's drift
    // branch (camera.c func_8001E45C) swings the view using ONLY this value: with
    // DRIFTING_EFFECT set but unk_078 == 0 it parks camera->unk_B0 at 0 and slows
    // its tracking limit to 100, so a puppet that "is drifting" without this field
    // gets a locked, sluggish camera - which feels exactly like "I cannot steer".
    // The lean byte is not a substitute: the camera halves/scales unk_078 directly.
    int16_t steer;
    // v20: the owner's drift charge tier (player->driftState: 0 white, 1 yellow,
    // 2+ orange) and how long it has been drifting (player->driftDuration, capped
    // at 0x64 by vanilla so it fits a byte). Both are written only inside the
    // movement path (func_8002A8A4 via :3870, func_8002C11C via :1864), which a
    // puppet never runs, so a remote kart could never show more than white smoke
    // no matter how long it drifted - and the mini-turbo boost it announces
    // was invisible for the same reason. The particle colour itself is chosen at
    // spawn time from player->driftState (set_drift_particles) and the 32x32
    // texture from driftDuration >= 0x32 (render_player_drift_particles), so
    // mirroring these two bytes makes a remote kart's smoke escalate correctly.
    uint8_t driftState;
    uint8_t driftTimer;
    // v24: owner's player->unk_098, the engine-sound input. Bank-3 engine
    // voices take its address at start (func_800C9A88 -> func_800C1C88) and
    // rescale from it every frame (func_800C1E2C: pitch factor unk_098/1569 +
    // 0.35); the idle/rev transitions also threshold it (func_800C5E38 >400,
    // func_800C6108 <1800). The movement path writes it every tick on
    // CPU/human karts (currentSpeed^2/25, 0..~4100), and a puppet skips that
    // path - so without this field its engine voice never rose with speed.
    // Stored clamped to 0..65535 (u16); 4 units per engine-pitch notch is
    // below what the 50 Hz audio mixer can resolve anyway.
    uint16_t enginePitch;
    // v25 battle: the owner's balloon count (gPlayerBalloonCount, -1 = out of
    // balloons through 2 = all three up). Only meaningful in a Battle; 0
    // outside it (the value never affects Versus/GP consumers).
    int8_t balloons;
    // v25 battle: the three gPlayerBalloonStatus slots, packed low byte per slot
    // (slot k in bits 2k..2k+1: 0 gone, 1 present, 2 departing). Lets a peer
    // mirror the exact pop animation (which balloon is departing) instead of
    // guessing from the count alone.
    uint8_t balloonStatus;
    // v25 battle: owner's fade alpha for the ghost-bomb transition (player->
    // alpha, 0..255). Mirrors the translucent fade-out of an eliminated kart.
    uint8_t battleAlpha;
    // v29: vertical-tumble/explosion-crash effect used by the ghost-bomb hit
    // reaction. Peers need it to render the same launch as the owner.
    uint8_t battleEffect;
    // v41: display-only owner-reported completed-lap count and cumulative
    // completion timestamps for laps 1..3, in centiseconds. Zero means that lap
    // was not completed; this never feeds ranking or final race results.
    uint32_t completedLaps;
    uint32_t lapTimeCs[3];
};

// One-shot briefing for a client that joins a race already in progress: the
// host hands it one of its AI filler karts, so the joiner must place its own
// fresh kart where that one is standing instead of behind the start line.
struct HandoffPayload {
    uint8_t slot;       // the slot the host just assigned (sanity check)
    uint8_t character;  // engine character id of the kart being taken over
    uint8_t lap;        // that kart's lap count
    uint8_t windowItem; // game ITEM_* in its item window, 0 = empty (carried over)
    uint8_t pathIndex;  // gPathIndexByPlayerId of the taken-over kart
    uint16_t nearestPoint; // gNearestPathPointByPlayerId (rank/hud continuity)
    int16_t angY;       // yaw, binary angle
    int32_t x, y, z;    // world position of the kart right now
    int32_t speed;      // 16.16
    // v25 battle: the taken-over kart's balloon count (gPlayerBalloonCount,
    // -1 eliminated..2 live; unused 0 outside Battle). A joiner seeds its own
    // balloon statuses from this so it starts with the same balloons the kart
    // was carrying instead of always 3 fresh ones.
    int8_t balloons;
};

struct EventPayload {
    uint8_t type;       // ItemEvent
    uint8_t slot;       // actor (validated against sender by the host)
    uint8_t itemId;     // NetItem
    uint8_t targetSlot; // kNoSlot for Use
    int32_t x, y, z;    // world position of the entity at release
    int32_t vx, vy, vz; // entity velocity at release (16.16)
    int32_t extra;      // banana settle timer (unk_04); 0 otherwise
};

// v10: a spectator asks for the kart on a specific grid row (the row it saw
// listed as takeable). Slot, not character: the row is what the list shows, and
// it avoids guessing which spare character the host gave that filler kart.
struct TakeoverPayload {
    uint8_t slot;
};

struct ReadyPayload {
    uint8_t ready;
};

struct SelectPayload {
    uint8_t character;
};

// Lobby rename (client -> host). The host writes it into the sender's roster slot
// and rebroadcasts the Lobby, so every machine sees the new name without a rejoin.
struct RenamePayload {
    char name[kMaxNameLen];
};

struct PausePayload {
    uint8_t paused;
};

// v22: a client telling the host it is LEAVING on purpose (its Leave() button),
// as opposed to a socket that just died. The reason is free-form for the log
// only; the wire meaning is "release this slot NOW, before TCP teardown is
// noticed", which lets the host hand the kart to an AI filler a frame earlier
// and drop the roster entry without waiting for the disconnect event.
struct ByePayload {
    char reason[kMaxNameLen];
};

struct ResultPayload {
    // Championship standings of the race that just ended, one entry PER
    // CHARACTER (see the GP block below): charOrder[r] is the characterId that
    // finished r-th, kNoSlot for a grid row nobody wore. Ordering is the host's
    // authoritative v12 progress rank, so the receiver needs no rank maths.
    uint8_t charOrder[kMaxPlayers];
    // v32: zero-based GP entry index; kNoSlot for standalone/legacy use.
    uint8_t gpRaceIndex;
    // v33: snapshot replay uses alreadyAwarded to avoid awarding points twice.
    uint8_t alreadyAwarded;
    // v33: Battle entries carry per-character result statistics. Normal races
    // leave hasBattleStats zero and use the timing arrays below instead.
    uint8_t hasBattleStats;
    uint8_t hitsByChar[kNumCharacters];
    int8_t balloonsByChar[kNumCharacters];
    uint32_t aliveCentisecondsByChar[kNumCharacters];
    // Normal-race times are produced by the host for every kart, including
    // puppets. Zero means that the kart did not complete that lap/race.
    uint32_t totalTimeCs[kNumCharacters];
    uint32_t lapTimeCs[kNumCharacters][3];
    // v35: remaining results time before the next Grand Prix track starts.
    // Replayed results update this value so late joiners do not restart it.
    uint16_t nextRaceSeconds;
};

// ---- Netplay Grand Prix (v13) ------------------------------------------------
// A GP is a host-owned sequence of single Versus races. The engine's own Grand
// Prix mode stays out of netplay (it is entangled with the cup/save/cursor
// screens), so the host keeps its own scoreboard and drives the sequence:
// GpStart freezes the map list and the points table, a Result lands after every
// race, and GpOver carries the final totals.
//
// Totals are keyed by CHARACTER, which is exactly the owner's rule "the points
// stick to Luigi, not to the player": a CPU filler wearing Luigi can lead the
// championship, a human who takes that kart over inherits Luigi's points, and
// the scoreboard can print a character name without knowing who drove it. The
// roster is locked for the whole GP (the lobby is only re-entered after the
// finale), so no two karts ever wear the same character across the sequence.
// Owner's championship distribution: 9/6/3/1 for the first four places and
// nothing below. Sent inside GpStart so every machine derives identical totals
// from the same Results.
constexpr uint8_t kGpDefaultPoints[kMaxPlayers] = { 9, 6, 3, 1, 0, 0, 0, 0 };

// Closing window: when the FIRST kart crosses the line a countdown starts for
// everybody still on track. When it expires each racer keeps the place it was
// in at that moment and scores accordingly. Host-configurable (multiplayer
// menu), default two minutes.
constexpr uint16_t kGpDefaultCloseSeconds = 120;

// Battle has a separate match clock, not the race finish-line closing timer.
constexpr uint16_t kBattleDefaultSeconds = 300;

struct GpStartPayload {
    uint8_t numTracks;                    // 1..kMaxGpTracks
    uint32_t trackHashes[kMaxGpTracks];   // FNV-1a resource hashes, race order
    uint8_t points[kMaxPlayers];          // points per finishing place (0..7)
    uint8_t cpuCount;                     // AI fillers, identical every race
    uint16_t closeSeconds;                // finish-line closing timer
    // The same packet doubles as the GP catch-up snapshot for a client that
    // joins a RUNNING session (mid-race spectator/takeover): GpStart is the only
    // thing that establishes a client's GP state, so a joiner that missed the
    // original must receive it again with the GP's current standing. At GP start
    // these are 0.
    uint8_t raceIndex;                    // race currently being decided
    uint32_t pointsByChar[kNumCharacters];// totals banked so far, per character
    // Bit c set = character c has taken part in this GP, so it belongs on the
    // championship board (kNumCharacters == 8, so a byte is exactly enough).
    // Without it a joiner's board can only list characters that have SCORING on
    // the totals above, and a mid-race joiner of a GP that has not awarded
    // points yet sees an empty board until the first Result lands.
    uint8_t presentMask;
    // v32: configured Battle match duration, replicated with the GP snapshot.
    uint16_t battleSeconds;
};

// host -> all: the first kart has finished, the closing timer runs. Every
// machine shows the countdown; the host alone decides when it expires and sends
// the Result. Second resolution is plenty (LAN).
struct GpClosePayload {
    uint16_t seconds;
};

// host -> all: this kart crossed the line at this race clock. Recorded in finish
// order so both machines can show "who is already in, at what time, for how many
// points" while the closing timer is still running.
struct GpFinishPayload {
    uint8_t character; // who finished
    // gCourseTimer x 100, the HUD's centisecond unit. Deliberately 32-bit: a
    // uint16 would cap at 655 s, and a full grid plus the closing timer on a long
    // track can pass that, which would wrap the displayed finish time.
    uint32_t timeCs;
};

struct GpOverPayload {
    uint32_t pointsByChar[kNumCharacters]; // final championship totals per character
};

// ---- Netplay Battle (v25/v28) ------------------------------------------------
// A Battle is a host-arbitrated match on one of the four battle arenas. Balloon
// state, fade alpha and the ghost-bomb flags live per-kart on the owner's
// machine and ride the existing State snapshot byte-for-byte (see StatePayload
// v25 fields). Only the match END is host-decided: the host is the one machine
// that sees every kart's balloon count, so it alone names the winner and
// broadcasts the elimination order. Clients never pick a winner themselves.
struct BattleOverPayload {
    uint8_t winnerSlot;                 // lobby slot of the last kart standing
    uint8_t elimCount;                  // how many karts were eliminated (0..7)
    uint8_t elimSlots[kMaxPlayers];     // elimination order, kNoSlot-padded
    uint8_t hitCounts[kMaxPlayers];     // v30: hits landed by each lobby slot
    int8_t balloonsRemaining[kMaxPlayers]; // v31: remaining balloons (0 = eliminated)
    uint32_t aliveCentiseconds[kMaxPlayers]; // v30: host-authoritative time alive
    // v32: entry identity and the host's explicit final order. orderCount == 0
    // means use the legacy winner/elimination reconstruction.
    uint8_t gpRaceIndex;
    uint8_t orderCount;
    uint8_t orderSlots[kMaxPlayers];
};

struct BattleTimerPayload {
    uint8_t active;
    uint16_t seconds; // remaining seconds when active, configured duration otherwise
};
// all -> host -> all: a ghost bomb entered its explosion phase via
// func_8008FC1C. The host relays it; every machine runs the same short transition
// before converting the puppet to a harmless, translucent roaming ghost.
struct BattleGhostPayload {
    uint8_t slot;                       // lobby slot of the ghost that reset
};

constexpr uint8_t kBattleGhostTransitionFrames = 18;
// Bug 21: let the mutual vertical-tumble/launch play before the bomb's visual
// explosion/smoke transition begins. Owner and peers use the same delay.
constexpr uint8_t kBattleGhostHitReactionFrames = 18;
inline uint8_t BattleGhostTransitionNext(uint8_t remaining) {
    return remaining > 0 ? (uint8_t) (remaining - 1) : 0;
}
inline bool BattleGhostTransitionComplete(uint8_t remaining) {
    return remaining == 1;
}

// Add one race's points to the running totals. placeByChar[c] is that character's
// finish place (0 = winner) or kNoSlot if it was not on the grid; any other
// out-of-range value scores nothing. Pure: the scoreboard arithmetic is
// unit-testable and every machine computes identical totals from one Result.
inline void GpAwardPoints(const uint8_t placeByChar[kNumCharacters], const uint8_t points[kMaxPlayers],
                          uint32_t totalsByChar[kNumCharacters]) {
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        if (placeByChar[c] < kMaxPlayers) {
            totalsByChar[c] += points[placeByChar[c]];
        }
    }
}

// Relative gap for the live overlay. A zero leader total means that no valid
// comparison exists at this completed lap; equal totals have no positive gap.
inline uint32_t GpRelativeGapCs(uint32_t lapTotal, uint32_t leaderTotal) {
    return leaderTotal != 0 && lapTotal > leaderTotal ? lapTotal - leaderTotal : 0;
}

// Render a race-clock time (centiseconds, the unit the HUD timer uses - see
// func_8004F6D0 in render_objects.c, which divides the same value by 60000/6000/
// 1000/100/10) as "M:SS.CC". out must hold at least 12 bytes. Shared by the
// overlay and the scoreboard so both print identical times, and unit-testable.
inline void GpFormatTime(uint32_t timeCs, char* out, size_t outSize) {
    const uint32_t minutes = timeCs / 6000u;
    const uint32_t seconds = (timeCs / 100u) % 60u;
    const uint32_t centis = timeCs % 100u;
    snprintf(out, outSize, "%u:%02u.%02u", minutes, seconds, centis);
}

// Invert a Result's finish order into the place-by-character form GpAwardPoints
// wants. order[] is the (already host-sorted) character per finishing place,
// kNoSlot-padded.
inline void GpPlaceByChar(const uint8_t order[kMaxPlayers], uint8_t placeByChar[kNumCharacters]) {
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        placeByChar[c] = kNoSlot;
    }
    for (uint8_t place = 0; place < kMaxPlayers; place++) {
        if (order[place] < kNumCharacters) {
            placeByChar[order[place]] = place;
        }
    }
}

// Championship order: highest total first. Ties keep ascending characterId, which
// makes the result deterministic and identical on every machine. Fills outOrder
// with the karts that took part (others kNoSlot) and returns how many there were.
// present[c] marks characters that raced at least once, so a kart that never
// appeared cannot show up at 0 points.
// ponytail: a tie-break by race wins would be nicer; upgrade path is a second
// key passed alongside totalsByChar.
inline uint8_t GpStandingsOrder(const uint32_t totalsByChar[kNumCharacters], const bool present[kNumCharacters],
                                uint8_t outOrder[kNumCharacters]) {
    uint8_t n = 0;
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        if (present[c]) {
            outOrder[n++] = c;
        }
    }
    // Selection sort: (points desc, character asc). n <= 8, so keep it dumb.
    for (uint8_t i = 0; i + 1 < n; i++) {
        uint8_t best = i;
        for (uint8_t j = i + 1; j < n; j++) {
            if (totalsByChar[outOrder[j]] > totalsByChar[outOrder[best]]) {
                best = j;
            }
        }
        uint8_t t = outOrder[i];
        outOrder[i] = outOrder[best];
        outOrder[best] = t;
    }
    for (uint8_t i = n; i < kNumCharacters; i++) {
        outOrder[i] = kNoSlot;
    }
    return n;
}

// ---- Netplay Battle pure helpers (v25) ---------------------------------------
// Mirror the engine's balloon bookkeeping without needing the game headers so
// the scoring/replication core stays unit-testable in net_selfcheck.
//
// Vanilla pop_player_balloon (code_80057C60.c): gPlayerBalloonCount starts at 2
// (all three balloons present: index 2,1,0) and each pop marks that balloon
// departing (status |= 2) then decrements. A count below 0 means the kart is
// out of balloons -> eliminated (func_8008FD4C -> LOSE_BATTLE_EFFECT).
// prev/next are counts (-1 eliminated through 2 live). Returns the balloon index
// that just started departing, or -1 if no pop happened (no decrement).
inline int8_t BattlePopIndex(int8_t prev, int8_t next) {
    if (next < prev && next >= -1 && prev >= 0 && prev <= 3) {
        return prev; // the balloon at the old count index went departing
    }
    return -1;
}

// Mirror vanilla update_player_battle_status: scan the present karts that are
// still live (balloons >= 0). alive == 1 -> that kart wins; alive == 0 -> the
// first eliminated kart (vanilla's fallback when a simultaneous wipe took the
// field down) wins. Returns the winning index, or -1 while the match continues.
// present[i] marks karts on the field (PLAYER_EXISTS); eliminated karts have
// balloons < 0. All karts in the vanilla scan have PLAYER_CINEMATIC_MODE set
// once out, which the owner machine mirrors; this pure helper only keys on
// balloons so it stays verifiable without the engine's Player struct.
inline int8_t BattleWinner(const int8_t balloons[kMaxPlayers], const bool present[kMaxPlayers]) {
    int8_t alive[kMaxPlayers];
    int8_t aliveCount = 0;
    int8_t firstDead = -1;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (!present[i]) {
            continue;
        }
        if (balloons[i] < 0) {
            if (firstDead < 0) {
                firstDead = (int8_t) i;
            }
        } else {
            alive[aliveCount++] = (int8_t) i;
        }
    }
    if (aliveCount == 1) {
        return alive[0];
    }
    if (aliveCount == 0) {
        return firstDead;
    }
    return -1;
}

// Bug 31: end a net Battle when every living kart is a CPU filler. The caller
// supplies lobby ownership separately because remote human karts are puppets and
// may not carry PLAYER_HUMAN on the host. Returns the first living CPU kart, or
// -1 while a human is alive or no kart is alive (the vanilla all-dead path then
// handles the result).
inline int8_t BattleCpuOnlyWinner(const int8_t balloons[kMaxPlayers], const bool present[kMaxPlayers],
                                  const bool humanParticipant[kMaxPlayers]) {
    int8_t firstCpu = -1;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (!present[i] || balloons[i] < 0) {
            continue;
        }
        if (humanParticipant[i]) {
            return -1; // a human participant is still alive: match continues
        }
        if (firstCpu < 0) {
            firstCpu = (int8_t) i;
        }
    }
    return firstCpu;
}

// Convert the host's elimination payload into result-screen order. The winner
// is first, known eliminations are then listed from last eliminated to first,
// and any participants missing from a malformed/truncated payload are retained
// as unrecorded survivors. participantMask is a bit per lobby slot.
inline uint8_t BattleResultOrder(const BattleOverPayload& result, uint16_t participantMask,
                                 uint8_t outOrder[kMaxPlayers]) {
    if (result.orderCount > 0) {
        bool seen[kMaxPlayers] = {};
        uint8_t count = 0;
        const uint8_t limit = result.orderCount > kMaxPlayers ? kMaxPlayers : result.orderCount;
        for (uint8_t i = 0; i < limit; i++) {
            const uint8_t slot = result.orderSlots[i];
            if (slot < kMaxPlayers && (participantMask & (uint16_t) (1u << slot)) != 0 && !seen[slot]) {
                seen[slot] = true;
                outOrder[count++] = slot;
            }
        }
        for (uint8_t slot = 0; slot < kMaxPlayers && count < kMaxPlayers; slot++) {
            if ((participantMask & (uint16_t) (1u << slot)) != 0 && !seen[slot]) {
                seen[slot] = true;
                outOrder[count++] = slot;
            }
        }
        return count;
    }
    const uint8_t eliminationCount = result.elimCount > kMaxPlayers ? kMaxPlayers : result.elimCount;
    bool seen[kMaxPlayers] = {};
    uint16_t recorded = 0;
    uint8_t count = 0;
    for (uint8_t i = 0; i < eliminationCount; i++) {
        const uint8_t slot = result.elimSlots[i];
        if (slot < kMaxPlayers) {
            recorded |= (uint16_t) (1u << slot);
        }
    }
    const auto add = [&](uint8_t slot) {
        if (slot < kMaxPlayers && !seen[slot] && count < kMaxPlayers) {
            seen[slot] = true;
            outOrder[count++] = slot;
        }
    };
    add(result.winnerSlot);
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        if ((participantMask & (uint16_t) (1u << slot)) != 0 && (recorded & (uint16_t) (1u << slot)) == 0) {
            add(slot);
        }
    }
    for (uint8_t i = eliminationCount; i > 0 && count < kMaxPlayers; i--) {
        const uint8_t slot = result.elimSlots[i - 1];
        if (slot != result.winnerSlot) {
            add(slot);
        }
    }
    return count;
}

// Timeout order: survivors first (most balloons, then lowest slot), followed by
// eliminated karts from last eliminated to first. participantMask must be frozen
// from the start grid, not recomputed from a roster changed by a later join.
inline uint8_t BattleTimeoutOrder(const int8_t balloons[kMaxPlayers], uint16_t participantMask,
                                  const uint8_t* elimSlots, uint8_t elimCount, uint8_t outOrder[kMaxPlayers]) {
    bool seen[kMaxPlayers] = {};
    bool eliminated[kMaxPlayers] = {};
    const uint8_t recorded = elimCount > kMaxPlayers ? kMaxPlayers : elimCount;
    for (uint8_t i = 0; i < recorded; i++) {
        if (elimSlots[i] < kMaxPlayers) {
            eliminated[elimSlots[i]] = true;
        }
    }
    uint8_t count = 0;
    const auto add = [&](uint8_t slot) {
        if (slot < kMaxPlayers && (participantMask & (uint16_t) (1u << slot)) != 0 && !seen[slot] &&
            count < kMaxPlayers) {
            seen[slot] = true;
            outOrder[count++] = slot;
        }
    };
    for (;;) {
        uint8_t best = kNoSlot;
        for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
            if ((participantMask & (uint16_t) (1u << slot)) == 0 || seen[slot] || eliminated[slot] ||
                balloons[slot] < 0) {
                continue;
            }
            if (best == kNoSlot || balloons[slot] > balloons[best] ||
                (balloons[slot] == balloons[best] && slot < best)) {
                best = slot;
            }
        }
        if (best == kNoSlot) {
            break;
        }
        add(best);
    }
    for (uint8_t i = recorded; i > 0; i--) {
        add(elimSlots[i - 1]);
    }
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        add(slot);
    }
    return count;
}

// Serialization for the Battle packets.
inline void Write(ByteWriter& w, const BattleOverPayload& p) {
    w.u8(p.winnerSlot);
    w.u8(p.elimCount);
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        w.u8(p.elimSlots[i]);
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        w.u8(p.hitCounts[i]);
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        w.u8((uint8_t) p.balloonsRemaining[i]);
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        w.u32(p.aliveCentiseconds[i]);
    }
    w.u8(p.gpRaceIndex);
    w.u8(p.orderCount);
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        w.u8(p.orderSlots[i]);
    }
}
inline void Read(ByteReader& r, BattleOverPayload& p) {
    p.winnerSlot = r.u8();
    p.elimCount = r.u8();
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        p.elimSlots[i] = r.u8();
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        p.hitCounts[i] = r.u8();
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        p.balloonsRemaining[i] = (int8_t) r.u8();
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        p.aliveCentiseconds[i] = r.u32();
    }
    p.gpRaceIndex = r.u8();
    p.orderCount = r.u8();
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        p.orderSlots[i] = r.u8();
    }
}

inline void Write(ByteWriter& w, const BattleTimerPayload& p) {
    w.u8(p.active);
    w.u16(p.seconds);
}
inline void Read(ByteReader& r, BattleTimerPayload& p) {
    p.active = r.u8();
    p.seconds = r.u16();
}

inline void Write(ByteWriter& w, const BattleGhostPayload& p) { w.u8(p.slot); }
inline void Read(ByteReader& r, BattleGhostPayload& p) { p.slot = r.u8(); }

// ------------------------------------------------------------- serialization

inline void Write(ByteWriter& w, const HelloPayload& p) {
    w.str(p.name, kMaxNameLen);
    w.u8(p.protocol);
    w.u32(p.modsetHash);
}
inline void Read(ByteReader& r, HelloPayload& p) {
    r.str(p.name, kMaxNameLen);
    p.protocol = r.u8();
    p.modsetHash = r.u32();
}

inline void Write(ByteWriter& w, const WelcomePayload& p) {
    w.u8(p.slot);
    w.u8(p.spectating);
    w.u32(p.modsetHash);
    w.str(p.version, kGameVersionLen);
}
inline void Read(ByteReader& r, WelcomePayload& p) {
    p.slot = r.u8();
    p.spectating = r.u8();
    p.modsetHash = r.u32();
    r.str(p.version, kGameVersionLen);
}

inline void Write(ByteWriter& w, const TakeoverPayload& p) { w.u8(p.slot); }
inline void Read(ByteReader& r, TakeoverPayload& p) { p.slot = r.u8(); }

inline void Write(ByteWriter& w, const LobbySlot& p) {
    w.str(p.name, kMaxNameLen);
    w.u8(p.slot);
    w.u8(p.ready);
    w.u8(p.character);
    w.u8(p.used);
    w.u8(p.takeable);
}
inline void Read(ByteReader& r, LobbySlot& p) {
    r.str(p.name, kMaxNameLen);
    p.slot = r.u8();
    p.ready = r.u8();
    p.character = r.u8();
    p.used = r.u8();
    p.takeable = r.u8();
}

inline void Write(ByteWriter& w, const ItemRule& p) {
    w.u8(p.itemId);
    w.u8(p.mode);
    w.u16(p.globalSeconds);
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        w.u16(p.kartSeconds[slot]);
    }
    w.u8(p.rankMin);
    w.u8(p.rankMax);
    for (uint8_t rank = 0; rank < kMaxPlayers; rank++) {
        w.u8(p.rankWeight[rank]);
    }
}
inline void Read(ByteReader& r, ItemRule& p) {
    p.itemId = r.u8();
    p.mode = r.u8();
    p.globalSeconds = r.u16();
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        p.kartSeconds[slot] = r.u16();
    }
    p.rankMin = r.u8();
    p.rankMax = r.u8();
    for (uint8_t rank = 0; rank < kMaxPlayers; rank++) {
        p.rankWeight[rank] = r.u8();
    }
}
inline void SanitizeItemRule(ItemRule& rule);

inline std::string SerializeItemRule(const ItemRule& rule) {
    char text[256];
    snprintf(text, sizeof(text), "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", (unsigned) rule.itemId,
             (unsigned) rule.mode, (unsigned) rule.globalSeconds, (unsigned) rule.kartSeconds[0],
             (unsigned) rule.rankMin, (unsigned) rule.rankMax,
             (unsigned) rule.rankWeight[0], (unsigned) rule.rankWeight[1], (unsigned) rule.rankWeight[2],
             (unsigned) rule.rankWeight[3], (unsigned) rule.rankWeight[4], (unsigned) rule.rankWeight[5],
             (unsigned) rule.rankWeight[6], (unsigned) rule.rankWeight[7]);
    return text;
}

inline bool ParseItemRule(const char* text, ItemRule& rule) {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    unsigned int v[14] = {};
    int consumed = 0;
    if (sscanf(text, "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u%n", &v[0], &v[1], &v[2], &v[3], &v[4],
               &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11], &v[12], &v[13], &consumed) != 14 ||
        text[consumed] != '\0' || v[0] >= 16 || (v[1] != (uint8_t) ItemRuleMode::Limit &&
                                                  v[1] != (uint8_t) ItemRuleMode::Ban) ||
        v[2] > 3600 || v[3] > 3600 || v[4] >= kMaxPlayers || v[5] >= kMaxPlayers) {
        return false;
    }
    for (uint8_t i = 6; i < 14; i++) {
        if (v[i] > 100) {
            return false;
        }
    }
    rule.itemId = (uint8_t) v[0];
    rule.mode = (uint8_t) v[1];
    rule.globalSeconds = (uint16_t) v[2];
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        rule.kartSeconds[slot] = (uint16_t) v[3];
    }
    rule.rankMin = (uint8_t) v[4];
    rule.rankMax = (uint8_t) v[5];
    for (uint8_t rank = 0; rank < kMaxPlayers; rank++) {
        rule.rankWeight[rank] = (uint8_t) v[6 + rank];
    }
    SanitizeItemRule(rule);
    return true;
}

inline void SanitizeItemRule(ItemRule& rule) {
    if (rule.mode != (uint8_t) ItemRuleMode::Limit && rule.mode != (uint8_t) ItemRuleMode::Ban) {
        rule.mode = (uint8_t) ItemRuleMode::Limit;
    }
    rule.globalSeconds = std::min<uint16_t>(rule.globalSeconds, 3600);
    rule.rankMin = std::min<uint8_t>(rule.rankMin, kMaxPlayers - 1);
    rule.rankMax = std::min<uint8_t>(rule.rankMax, kMaxPlayers - 1);
    if (rule.rankMin > rule.rankMax) {
        const uint8_t tmp = rule.rankMin;
        rule.rankMin = rule.rankMax;
        rule.rankMax = tmp;
    }
    const uint16_t sharedKartSeconds = std::min<uint16_t>(rule.kartSeconds[0], 3600);
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        rule.kartSeconds[slot] = sharedKartSeconds;
        rule.rankWeight[slot] = std::min<uint8_t>(rule.rankWeight[slot], 100);
    }
}
inline void WriteItemRules(ByteWriter& w, const ItemRule* rules, uint8_t count) {
    w.u8(count <= kMaxItemRules ? count : kMaxItemRules);
    for (uint8_t i = 0; i < kMaxItemRules; i++) {
        Write(w, rules[i]);
    }
}
inline uint8_t ReadItemRules(ByteReader& r, ItemRule* rules) {
    const uint8_t count = r.u8();
    const uint8_t validCount = count <= kMaxItemRules ? count : 0;
    for (uint8_t i = 0; i < kMaxItemRules; i++) {
        Read(r, rules[i]);
        SanitizeItemRule(rules[i]);
    }
    return validCount;
}
inline bool ItemRuleApplies(const ItemRule& rule, uint8_t rank, uint32_t roll) {
    if (rule.mode == (uint8_t) ItemRuleMode::Ban) {
        return false;
    }
    if (rank >= kMaxPlayers) {
        return false;
    }
    return rule.rankWeight[rank] > 0 && roll < rule.rankWeight[rank];
}
inline bool ItemCooldownOpen(int32_t lastAwardMs, int32_t nowMs, uint16_t seconds) {
    return seconds == 0 || lastAwardMs < 0 || nowMs < lastAwardMs ||
           nowMs - lastAwardMs >= (int32_t) seconds * 1000;
}

inline void Write(ByteWriter& w, const LobbyPayload& p) {
    w.u8(p.numSlots);
    w.u8(p.gameMode);
    w.u32(p.trackId);
    w.u8(p.cpuCount);
    w.u8(p.battleHitLog);
    w.u8(p.gpTrackCount <= kMaxGpTracks ? p.gpTrackCount : kMaxGpTracks);
    for (uint8_t i = 0; i < kMaxGpTracks; i++) {
        w.u32(p.gpTrackHashes[i]);
    }
    WriteItemRules(w, p.itemRules, p.itemRuleCount);
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        Write(w, p.slots[i]);
    }
}
inline void Read(ByteReader& r, LobbyPayload& p) {
    p.numSlots = r.u8();
    p.gameMode = r.u8();
    p.trackId = r.u32();
    p.cpuCount = r.u8();
    p.battleHitLog = r.u8();
    const uint8_t gpTrackCount = r.u8();
    p.gpTrackCount = gpTrackCount <= kMaxGpTracks ? gpTrackCount : 0;
    for (uint8_t i = 0; i < kMaxGpTracks; i++) {
        p.gpTrackHashes[i] = r.u32();
    }
    p.itemRuleCount = ReadItemRules(r, p.itemRules);
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        Read(r, p.slots[i]);
    }
}

inline void Write(ByteWriter& w, const StartPayload& p) {
    w.u8(p.gameMode);
    w.u32(p.trackId);
    w.u32(p.seed);
    w.u8(p.cpuCount);
    w.u16(p.startMask);
    w.u8(p.gpRaceIndex);
    w.u16(p.ccSpeedTenths);
    w.u8(p.battleHitLog);
    w.u16(p.battleSeconds);
    WriteItemRules(w, p.itemRules, p.itemRuleCount);
}
inline void Read(ByteReader& r, StartPayload& p) {
    p.gameMode = r.u8();
    p.trackId = r.u32();
    p.seed = r.u32();
    p.cpuCount = r.u8();
    p.startMask = r.u16();
    p.gpRaceIndex = r.u8();
    p.ccSpeedTenths = r.u16();
    p.battleHitLog = r.u8();
    p.battleSeconds = r.u16();
    p.itemRuleCount = ReadItemRules(r, p.itemRules);
}

inline void Write(ByteWriter& w, const StatePayload& p) {
    w.u8(p.slot);
    w.u8(p.lap);
    w.u8(p.pathIndex);
    w.u8(p.flags);
    w.u8(p.lightning);
    w.u8(p.size);
    w.i16(p.angX);
    w.i16(p.angY);
    w.i16(p.angZ);
    w.i32(p.x);
    w.i32(p.y);
    w.i32(p.z);
    w.i32(p.speed);
    w.u16(p.tumbleFrame);
    w.u8(p.flags2);
    w.u8(p.windowItem);
    w.u8(p.rank);
    w.i16(p.lean);
    w.i16(p.steer);
    w.u8(p.driftState);
    w.u8(p.driftTimer);
    w.u16(p.enginePitch);
    w.u8((uint8_t) p.balloons);   // v25 battle: gPlayerBalloonCount (-1..2)
    w.u8(p.balloonStatus);        // v25 battle: packed 3x2-bit status
    w.u8(p.battleAlpha);          // v25 battle: fade alpha
    w.u8(p.battleEffect);         // v29: vertical-tumble hit reaction
    w.u32(p.completedLaps);       // v41: owner-reported completed laps
    for (uint8_t lap = 0; lap < 3; lap++) {
        w.u32(p.lapTimeCs[lap]);  // v41: live completed-lap display timestamps
    }
}
inline void Read(ByteReader& r, StatePayload& p) {
    p.slot = r.u8();
    p.lap = r.u8();
    p.pathIndex = r.u8();
    p.flags = r.u8();
    p.lightning = r.u8();
    p.size = r.u8();
    p.angX = r.i16();
    p.angY = r.i16();
    p.angZ = r.i16();
    p.x = r.i32();
    p.y = r.i32();
    p.z = r.i32();
    p.speed = r.i32();
    p.tumbleFrame = r.u16();
    p.flags2 = r.u8();
    p.windowItem = r.u8();
    p.rank = r.u8();
    p.lean = r.i16();
    p.steer = r.i16();
    p.driftState = r.u8();
    p.driftTimer = r.u8();
    p.enginePitch = r.u16();
    p.balloons = (int8_t) r.u8();
    p.balloonStatus = r.u8();
    p.battleAlpha = r.u8();
    p.battleEffect = r.u8();
    p.completedLaps = r.u32();
    for (uint8_t lap = 0; lap < 3; lap++) {
        p.lapTimeCs[lap] = r.u32();
    }
}

inline void Write(ByteWriter& w, const HandoffPayload& p) {
    w.u8(p.slot);
    w.u8(p.character);
    w.u8(p.lap);
    w.u8(p.windowItem);
    w.u8(p.pathIndex);
    w.u16(p.nearestPoint);
    w.i16(p.angY);
    w.i32(p.x);
    w.i32(p.y);
    w.i32(p.z);
    w.i32(p.speed);
    w.u8((uint8_t) p.balloons);   // v25 battle: taken-over kart's balloon count
}
inline void Read(ByteReader& r, HandoffPayload& p) {
    p.slot = r.u8();
    p.character = r.u8();
    p.lap = r.u8();
    p.windowItem = r.u8();
    p.pathIndex = r.u8();
    p.nearestPoint = r.u16();
    p.angY = r.i16();
    p.x = r.i32();
    p.y = r.i32();
    p.z = r.i32();
    p.speed = r.i32();
    p.balloons = (int8_t) r.u8();
}

inline void Write(ByteWriter& w, const EventPayload& p) {
    w.u8(p.type);
    w.u8(p.slot);
    w.u8(p.itemId);
    w.u8(p.targetSlot);
    w.i32(p.x);
    w.i32(p.y);
    w.i32(p.z);
    w.i32(p.vx);
    w.i32(p.vy);
    w.i32(p.vz);
    w.i32(p.extra);
}
inline void Read(ByteReader& r, EventPayload& p) {
    p.type = r.u8();
    p.slot = r.u8();
    p.itemId = r.u8();
    p.targetSlot = r.u8();
    p.x = r.i32();
    p.y = r.i32();
    p.z = r.i32();
    p.vx = r.i32();
    p.vy = r.i32();
    p.vz = r.i32();
    p.extra = r.i32();
}

inline void Write(ByteWriter& w, const ReadyPayload& p) { w.u8(p.ready); }
inline void Read(ByteReader& r, ReadyPayload& p) { p.ready = r.u8(); }

inline void Write(ByteWriter& w, const SelectPayload& p) { w.u8(p.character); }
inline void Read(ByteReader& r, SelectPayload& p) { p.character = r.u8(); }

inline void Write(ByteWriter& w, const RenamePayload& p) { w.str(p.name, kMaxNameLen); }
inline void Read(ByteReader& r, RenamePayload& p) { r.str(p.name, kMaxNameLen); }

inline void Write(ByteWriter& w, const PausePayload& p) { w.u8(p.paused); }
inline void Read(ByteReader& r, PausePayload& p) { p.paused = r.u8(); }

inline void Write(ByteWriter& w, const ByePayload& p) { w.str(p.reason, kMaxNameLen); }
inline void Read(ByteReader& r, ByePayload& p) { r.str(p.reason, kMaxNameLen); }

inline void Write(ByteWriter& w, const ResultPayload& p) {
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        w.u8(p.charOrder[i]);
    }
    w.u8(p.gpRaceIndex);
    w.u8(p.alreadyAwarded);
    w.u8(p.hasBattleStats);
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        w.u8(p.hitsByChar[c]);
        w.u8((uint8_t) p.balloonsByChar[c]);
        w.u32(p.aliveCentisecondsByChar[c]);
        w.u32(p.totalTimeCs[c]);
        for (uint8_t lap = 0; lap < 3; lap++) {
            w.u32(p.lapTimeCs[c][lap]);
        }
    }
    w.u16(p.nextRaceSeconds);
}
inline void Read(ByteReader& r, ResultPayload& p) {
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        p.charOrder[i] = r.u8();
    }
    p.gpRaceIndex = r.u8();
    p.alreadyAwarded = r.u8();
    p.hasBattleStats = r.u8();
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        p.hitsByChar[c] = r.u8();
        p.balloonsByChar[c] = (int8_t) r.u8();
        p.aliveCentisecondsByChar[c] = r.u32();
        p.totalTimeCs[c] = r.u32();
        for (uint8_t lap = 0; lap < 3; lap++) {
            p.lapTimeCs[c][lap] = r.u32();
        }
    }
    p.nextRaceSeconds = r.u16();
}

inline void Write(ByteWriter& w, const GpStartPayload& p) {
    w.u8(p.numTracks);
    for (uint8_t i = 0; i < kMaxGpTracks; i++) {
        w.u32(p.trackHashes[i]);
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        w.u8(p.points[i]);
    }
    w.u8(p.cpuCount);
    w.u16(p.closeSeconds);
    w.u8(p.raceIndex);
    for (uint8_t i = 0; i < kNumCharacters; i++) {
        w.u32(p.pointsByChar[i]);
    }
    w.u8(p.presentMask);
    w.u16(p.battleSeconds);
}
inline void Read(ByteReader& r, GpStartPayload& p) {
    p.numTracks = r.u8();
    for (uint8_t i = 0; i < kMaxGpTracks; i++) {
        p.trackHashes[i] = r.u32();
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        p.points[i] = r.u8();
    }
    p.cpuCount = r.u8();
    p.closeSeconds = r.u16();
    p.raceIndex = r.u8();
    for (uint8_t i = 0; i < kNumCharacters; i++) {
        p.pointsByChar[i] = r.u32();
    }
    p.presentMask = r.u8();
    p.battleSeconds = r.u16();
}

inline void Write(ByteWriter& w, const GpClosePayload& p) { w.u16(p.seconds); }
inline void Read(ByteReader& r, GpClosePayload& p) { p.seconds = r.u16(); }

inline void Write(ByteWriter& w, const GpFinishPayload& p) {
    w.u8(p.character);
    w.u32(p.timeCs);
}
inline void Read(ByteReader& r, GpFinishPayload& p) {
    p.character = r.u8();
    p.timeCs = r.u32();
}

inline void Write(ByteWriter& w, const GpOverPayload& p) {
    for (uint8_t i = 0; i < kNumCharacters; i++) {
        w.u32(p.pointsByChar[i]);
    }
}
inline void Read(ByteReader& r, GpOverPayload& p) {
    for (uint8_t i = 0; i < kNumCharacters; i++) {
        p.pointsByChar[i] = r.u32();
    }
}

// --------------------------------------------------------------------- frame

template <typename T>
std::vector<uint8_t> Pack(PacketType type, const T& payload) {
    ByteWriter w;
    Write(w, payload);
    std::vector<uint8_t> out;
    out.reserve(kHeaderSize + w.buf.size());
    out.push_back('S');
    out.push_back('K');
    out.push_back((uint8_t) type);
    uint16_t len = (uint16_t) w.buf.size();
    out.push_back((uint8_t) len);
    out.push_back((uint8_t)(len >> 8));
    out.insert(out.end(), w.buf.begin(), w.buf.end());
    return out;
}

struct FrameHeader {
    PacketType type;
    uint16_t len;
};

inline bool ParseHeader(const uint8_t* p, size_t n, FrameHeader& out) {
    if (n < kHeaderSize || p[0] != 'S' || p[1] != 'K') {
        return false;
    }
    out.type = (PacketType) p[2];
    out.len = (uint16_t)(p[3] | (p[4] << 8));
    return true;
}

template <typename T>
bool UnpackPayload(const uint8_t* p, size_t n, T& out) {
    ByteReader r{ p, n };
    Read(r, out);
    return r.ok;
}

} // namespace SK::Net

#pragma pop_macro("u8")
#pragma pop_macro("u16")
#pragma pop_macro("u32")
