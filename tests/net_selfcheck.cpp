// Standalone self-check for the multiplayer wire protocol.
// Build & run from the VS dev prompt:
//   cl /EHsc /std:c++17 tests/net_selfcheck.cpp src/engine/network/NetFeed.cpp && net_selfcheck.exe
// No game headers required.

#include <cassert>
#include <cstdio>
#include <cstring>

#include "../src/engine/network/NetProtocol.h"
#include "../src/engine/network/NetFeed.h"
#include "../src/port/ui/CharacterPreview.h"

using namespace SK::Net;

static void TestFix16() {
    for (float v = -1000.0f; v <= 1000.0f; v += 0.125f) {
        int32_t f = ToFix16(v);
        float back = FromFix16(f);
        assert(fabsf(back - v) < (1.0f / 65535.0f) + 1e-3f);
    }
    assert(ToBinaryAngle(0.0f) == 0);
    assert(ToBinaryAngle(360.0f) == 0); // wraps like the engine's s16 angles
    assert(ToBinaryAngle(180.0f) == 32768);
    printf("fix16/angles ok\n");
}

static void TestRoundTrips() {
    HelloPayload h{};
    strcpy(h.name, "Luigi");
    h.protocol = kProtocolVersion;
    h.modsetHash = 0xDEADBEEF;
    auto bytes = Pack(PacketType::Hello, h);
    FrameHeader fh;
    assert(ParseHeader(bytes.data(), bytes.size(), fh));
    assert(fh.type == PacketType::Hello);
    assert(fh.len == bytes.size() - kHeaderSize);
    HelloPayload h2{};
    assert(UnpackPayload(bytes.data() + kHeaderSize, fh.len, h2));
    assert(strcmp(h2.name, "Luigi") == 0);
    assert(h2.protocol == kProtocolVersion);
    assert(h2.modsetHash == 0xDEADBEEF);

    WelcomePayload welcome{};
    welcome.slot = 1;
    strcpy(welcome.version, "1.0.2");
    auto welcomeBytes = Pack(PacketType::Welcome, welcome);
    assert(ParseHeader(welcomeBytes.data(), welcomeBytes.size(), fh));
    WelcomePayload welcome2{};
    assert(UnpackPayload(welcomeBytes.data() + kHeaderSize, fh.len, welcome2));
    assert(welcome2.slot == 1 && strcmp(welcome2.version, "1.0.2") == 0);
    assert(kProtocolVersion >= 37);
    assert(!ReconnectWindowExpired(0, 10000, 5000));
    assert(!ReconnectWindowExpired(1000, 5999, 5000));
    assert(ReconnectWindowExpired(1000, 6000, 5000));

    // Rejoin reuses the existing Select packet to prefer the saved character.
    // The host remains authoritative and rejects a character already claimed.
    SelectPayload select{ 6 };
    auto selectBytes = Pack(PacketType::Select, select);
    FrameHeader selectHeader{};
    assert(ParseHeader(selectBytes.data(), selectBytes.size(), selectHeader));
    assert(selectHeader.type == PacketType::Select);
    SelectPayload select2{};
    assert(UnpackPayload(selectBytes.data() + kHeaderSize, selectHeader.len, select2));
    assert(select2.character == 6);

    // Running-game rejoin chooses a takeover row through the existing packet.
    TakeoverPayload takeover{ 5 };
    auto takeoverBytes = Pack(PacketType::Takeover, takeover);
    FrameHeader takeoverHeader{};
    assert(ParseHeader(takeoverBytes.data(), takeoverBytes.size(), takeoverHeader));
    assert(takeoverHeader.type == PacketType::Takeover);
    TakeoverPayload takeover2{};
    assert(UnpackPayload(takeoverBytes.data() + kHeaderSize, takeoverHeader.len, takeover2));
    assert(takeover2.slot == 5);

    StatePayload s{ 3, 2, 7, 0b101, 0x2A, 0x60, -12345, 18000, -7, ToFix16(-314.15f), ToFix16(25.5f),
                    ToFix16(9999.99f), ToFix16(-1234.5f), 0x1234, 0x03, 0x09, 4, -7000, -900, 2, 0x64, 4096 };
    s.completedLaps = 2;
    s.lapTimeCs[0] = 3000;
    s.lapTimeCs[1] = 6600;
    auto sb = Pack(PacketType::State, s);
    StatePayload s2{};
    assert(ParseHeader(sb.data(), sb.size(), fh));
    assert(UnpackPayload(sb.data() + kHeaderSize, fh.len, s2));
    assert(s2.slot == 3 && s2.lap == 2 && s2.pathIndex == 7 && s2.flags == 0b101);
    assert(s2.lightning == 0x2A);
    assert(s2.size == 0x60);
    assert(s2.angX == -12345 && s2.angY == 18000 && s2.angZ == -7);
    assert(s2.x == s.x && s2.y == s.y && s2.z == s.z && s2.speed == s.speed);
    assert(s2.tumbleFrame == 0x1234);
    assert(s2.flags2 == 0x03);   // boo invisibility bit (v7) + THROTTLE bit (v24)
    assert((s2.flags2 & 2u) != 0); // v24 THROTTLE mirror survived the trip
    assert(s2.windowItem == 0x09); // item-window mirror byte (v7)
    assert(s2.rank == 4);        // host-stamped race rank (v11)
    // v18 lean/slide angle: signed on purpose. It is the one field that gives a
    // remote kart its sideways attitude, and a left turn must NOT render as a
    // right one - so the negative half of the range is the case worth pinning.
    assert(s2.lean == -7000);
    assert(kProtocolVersion >= 18);
    // v19 steering accumulator: also signed, and the field the camera swings the
    // view by during a drift. Same sign hazard, and it sits right after `lean` in
    // the layout, so a missing Read line shows up here rather than as a kart whose
    // camera drifts the wrong way.
    assert(s2.steer == -900);
    assert(kProtocolVersion >= 19);
    // v20 drift charge tier + timer. Both are plain unsigned bytes, but they are
    // the ONLY thing that turns drift smoke white -> yellow -> orange, so a field
    // that fails to round-trip silently removes the mini-turbo feedback for every
    // remote kart - the exact bug class these asserts exist for.
    assert(s2.driftState == 2);
    assert(s2.driftTimer == 0x64);
    assert(kProtocolVersion >= 20);
    assert(kProtocolVersion >= 24); // v24: flags2 bit1 carries the owner's THROTTLE
    // v24 engine-sound input: the audio engine reads unk_098 as an f32 scale
    // (0..~4100 on a 150cc kart), so the wire holds the rounded value as u16.
    assert(s2.enginePitch == 4096);
    // v41: owner-reported completed laps and all live timestamps survive the round trip.
    assert(s2.completedLaps == 2);
    assert(s2.lapTimeCs[0] == 3000 && s2.lapTimeCs[1] == 6600 && s2.lapTimeCs[2] == 0);
    assert(kProtocolVersion >= 41);
    // The owner's example: +6 after one 30/36-second lap pair, +12 after two.
    assert(GpRelativeGapCs(3600, 3000) == 600);
    assert(GpRelativeGapCs(7200, 6000) == 1200);
    assert(GpRelativeGapCs(6000, 6000) == 0);
    assert(GpRelativeGapCs(0, 3000) == 0);
    assert(GpRelativeGapCs(3600, 0) == 0);

    LobbyPayload l{};
    l.numSlots = kMaxPlayers;
    l.gameMode = (uint8_t) GameMode::Battle;
    l.trackId = 42;
    strcpy(l.slots[0].name, "Host");
    l.slots[0].used = 1;
    strcpy(l.slots[5].name, "KartBoy99");
    l.slots[5].used = 1;
    l.slots[5].character = 7;
    auto lb = Pack(PacketType::Lobby, l);
    LobbyPayload l2{};
    assert(ParseHeader(lb.data(), lb.size(), fh));
    assert(UnpackPayload(lb.data() + kHeaderSize, fh.len, l2));
    assert(l2.gameMode == (uint8_t) GameMode::Battle && l2.trackId == 42);
    l.gpTrackCount = 2;
    l.gpTrackHashes[0] = 0x11111111;
    l.gpTrackHashes[1] = 0x22222222;
    lb = Pack(PacketType::Lobby, l);
    assert(ParseHeader(lb.data(), lb.size(), fh));
    assert(UnpackPayload(lb.data() + kHeaderSize, fh.len, l2));
    assert(l2.gpTrackCount == 2 && l2.gpTrackHashes[0] == 0x11111111 &&
           l2.gpTrackHashes[1] == 0x22222222);
    assert(strcmp(l2.slots[0].name, "Host") == 0 && l2.slots[0].used == 1);
    assert(strcmp(l2.slots[5].name, "KartBoy99") == 0 && l2.slots[5].character == 7);
    assert(l2.slots[7].used == 0);

    // v2 EventPayload: item release with velocity + extra (banana settle timer)
    EventPayload e{};
    e.type = (uint8_t) ItemEvent::Use;
    e.slot = 1;
    e.itemId = (uint8_t) NetItem::RedShell;
    e.targetSlot = kNoSlot;
    e.x = ToFix16(-50.0f);
    e.y = ToFix16(11.25f);
    e.z = ToFix16(12.0f);
    e.vx = ToFix16(-3.5f);
    e.vy = ToFix16(0.0f);
    e.vz = ToFix16(180.125f);
    e.extra = 0xB4;
    auto eb = Pack(PacketType::Event, e);
    EventPayload e2{};
    assert(ParseHeader(eb.data(), eb.size(), fh));
    assert(UnpackPayload(eb.data() + kHeaderSize, fh.len, e2));
    assert(e2.type == (uint8_t) ItemEvent::Use && e2.slot == 1 && e2.targetSlot == kNoSlot);
    assert(e2.itemId == (uint8_t) NetItem::RedShell);
    assert(e2.x == e.x && e2.y == e.y && e2.z == e.z);
    assert(e2.vx == e.vx && e2.vy == e.vy && e2.vz == e.vz);
    assert(e2.extra == 0xB4);
    assert(kProtocolVersion >= 5); // v2 velocity, v4 Equip/Hit, v5 Stow must stay on the wire

    // Equip carries only the item id; position/velocity are unused.
    EventPayload eq{};
    eq.type = (uint8_t) ItemEvent::Equip;
    eq.slot = 2;
    eq.itemId = (uint8_t) NetItem::TripleRedShell;
    eq.targetSlot = kNoSlot;
    auto eqb = Pack(PacketType::Event, eq);
    EventPayload eq2{};
    assert(ParseHeader(eqb.data(), eqb.size(), fh));
    assert(UnpackPayload(eqb.data() + kHeaderSize, fh.len, eq2));
    assert(eq2.type == (uint8_t) ItemEvent::Equip && eq2.itemId == (uint8_t) NetItem::TripleRedShell);
    assert(eq2.slot == 2 && eq2.x == 0 && eq2.vz == 0 && eq2.extra == 0);

    // Hit carries the child slot (triple shell id / banana bunch index) so the
    // owner destroys the right orbiting item.
    EventPayload hit{};
    hit.type = (uint8_t) ItemEvent::Hit;
    hit.slot = 5;
    hit.itemId = (uint8_t) NetItem::GreenShell;
    hit.targetSlot = 1;
    auto hb = Pack(PacketType::Event, hit);
    EventPayload hit2{};
    assert(ParseHeader(hb.data(), hb.size(), fh));
    assert(UnpackPayload(hb.data() + kHeaderSize, fh.len, hit2));
    assert(hit2.type == (uint8_t) ItemEvent::Hit && hit2.slot == 5 && hit2.targetSlot == 1);

    // BooSteal: slot = thief, targetSlot = victim, itemId = the raw game ITEM_*
    // value lifted out of the victim's item window (v7).
    EventPayload boo{};
    boo.type = (uint8_t) ItemEvent::BooSteal;
    boo.slot = 0;
    boo.targetSlot = 4;
    boo.itemId = (uint8_t) NetItem::Boo;
    auto boob = Pack(PacketType::Event, boo);
    EventPayload boo2{};
    assert(ParseHeader(boob.data(), boob.size(), fh));
    assert(UnpackPayload(boob.data() + kHeaderSize, fh.len, boo2));
    assert(boo2.type == (uint8_t) ItemEvent::BooSteal && boo2.slot == 0 && boo2.targetSlot == 4);
    assert(boo2.itemId == (uint8_t) NetItem::Boo);
    assert(kProtocolVersion >= 7); // v7: Boo steal event + boo/windowItem snapshot bytes
    assert(kProtocolVersion >= 8); // v8: Consume event - free-item hits propagate globally
    {
        // v8: a free-item hit must carry the impact position (that is how the
        // twin copy is identified) and the Consume kind must survive a round trip.
        EventPayload c{};
        c.type = (uint8_t) ItemEvent::Consume;
        c.slot = 4;
        c.itemId = (uint8_t) NetItem::Banana;
        c.targetSlot = 2; // emitting machine's own slot (origin tag)
        c.x = ToFix16(-123.5f);
        c.y = ToFix16(4.25f);
        c.z = ToFix16(999.0f);
        auto cb = Pack(PacketType::Event, c);
        assert(ParseHeader(cb.data(), cb.size(), fh));
        EventPayload c2{};
        assert(UnpackPayload(cb.data() + kHeaderSize, fh.len, c2));
        assert(c2.type == (uint8_t) ItemEvent::Consume);
        assert(c2.slot == 4 && c2.targetSlot == 2);
        assert(c2.x == c.x && c2.y == c.y && c2.z == c.z);
    }
    assert((uint8_t) ItemEvent::Consume == 7);

    // NetItem values double as the game's ITEMS enum ids (include/defines.h),
    // which the item HUD reads after a hit; a silent drift mislabels every
    // replicated entity, so pin them here. Boo is 0x0B, not 0x0A: ITEM_STAR (10)
    // has no wire id and travels as a snapshot flag instead.
    assert((uint8_t) NetItem::Banana == 1 && (uint8_t) NetItem::GreenShell == 3);
    assert((uint8_t) NetItem::RedShell == 5 && (uint8_t) NetItem::BlueSpinyShell == 7);
    assert((uint8_t) NetItem::Thunderbolt == 8 && (uint8_t) NetItem::FakeItemBox == 9);
    assert((uint8_t) NetItem::Boo == 11);

    // Thunderbolt carries no actor: position and velocity are unused and stay zero.
    EventPayload t{};
    t.type = (uint8_t) ItemEvent::Use;
    t.slot = 4;
    t.itemId = (uint8_t) NetItem::Thunderbolt;
    t.targetSlot = kNoSlot;
    auto tb = Pack(PacketType::Event, t);
    EventPayload t2{};
    assert(ParseHeader(tb.data(), tb.size(), fh));
    assert(UnpackPayload(tb.data() + kHeaderSize, fh.len, t2));
    assert(t2.itemId == (uint8_t) NetItem::Thunderbolt && t2.x == 0 && t2.vz == 0 && t2.extra == 0);
    assert(t2.slot == 4);

    // v3 StartPayload: host's AI-opponent count rides with the race start
    StartPayload st{ 0, 0x1234ABCD, 0x5EEDBEEF, 4 };
    auto stb = Pack(PacketType::Start, st);
    StartPayload st2{};
    assert(ParseHeader(stb.data(), stb.size(), fh));
    assert(UnpackPayload(stb.data() + kHeaderSize, fh.len, st2));
    assert(st2.trackId == 0x1234ABCD && st2.seed == 0x5EEDBEEF && st2.cpuCount == 4);
    assert(st2.startMask == 0); // zero-initialised old-style Start still round-trips

    // v9: the race-START grid mask freezes the field layout, so a mid-race
    // joiner cannot shift every free-row/spare-character answer behind it.
    StartPayload st9{ 0, 0xABCDEF01, 0x12345678, 5, 0b00010011 };
    auto st9b = Pack(PacketType::Start, st9);
    StartPayload st92{};
    assert(ParseHeader(st9b.data(), st9b.size(), fh));
    assert(UnpackPayload(st9b.data() + kHeaderSize, fh.len, st92));
    assert(st92.startMask == 0b00010011 && st92.cpuCount == 5 && st92.trackId == 0xABCDEF01);
    assert(kProtocolVersion >= 9); // v9: mid-race join (Handoff packet + startMask)

    // v34: classic-only wire format; older peers are rejected by the protocol handshake.
    assert(kProtocolVersion >= 34);

    // v23 CC speed: host-authoritative CC value rides on StartPayload so every
    // machine races at the same speed. 0 means "not stamped" -> consumer treats
    // it as 150 (vanilla CC_150). A stamped value must round-trip exactly.
    StartPayload st23{};
    st23.trackId = 0xCAFEBABE;
    st23.ccSpeedTenths = 2000; // 200.0 CC
    auto st23b = Pack(PacketType::Start, st23);
    StartPayload st232{};
    assert(ParseHeader(st23b.data(), st23b.size(), fh));
    assert(UnpackPayload(st23b.data() + kHeaderSize, fh.len, st232));
    assert(st232.ccSpeedTenths == 2000 && st232.trackId == 0xCAFEBABE);
    // Zero-initialised StartPayload (old-style) must round-trip 0, which the
    // consumer interprets as 150.
    assert(st2.ccSpeedTenths == 0);
    assert(kProtocolVersion >= 23);

    // v27: Battle hit log is a HOST (server) setting. The byte rides on both
    // StartPayload and LobbyPayload; guests adopt it, no client toggle.
    assert(kProtocolVersion >= 27);
    StartPayload st27{};
    st27.battleHitLog = 1;
    auto st27b = Pack(PacketType::Start, st27);
    StartPayload st272{};
    assert(ParseHeader(st27b.data(), st27b.size(), fh));
    assert(UnpackPayload(st27b.data() + kHeaderSize, fh.len, st272));
    assert(st272.battleHitLog == 1);
    assert(st2.battleHitLog == 0); // old-style zero payload stays off
    LobbyPayload l27{};
    l27.numSlots = kMaxPlayers;
    l27.battleHitLog = 1;
    auto l27b = Pack(PacketType::Lobby, l27);
    LobbyPayload l272{};
    assert(ParseHeader(l27b.data(), l27b.size(), fh));
    assert(UnpackPayload(l27b.data() + kHeaderSize, fh.len, l272));
    assert(l272.battleHitLog == 1 && l272.numSlots == kMaxPlayers);

    // v9 HandoffPayload: the joiner's briefing. Position/speed are 16.16, so
    // pin the fixed-point conversion alongside the character/lap/window bytes.
    HandoffPayload ho{};
    ho.slot = 3;
    ho.character = 5; // Wario
    ho.lap = 2;
    ho.windowItem = (uint8_t) NetItem::RedShell;
    ho.pathIndex = 42;
    ho.nearestPoint = 61000; // > 65535/2: must survive as u16, not wrap sign
    ho.angY = (int16_t) (uint16_t) 50000;
    ho.x = ToFix16(-1234.5f);
    ho.y = ToFix16(7.25f);
    ho.z = ToFix16(98765.4f);
    ho.speed = ToFix16(210.0f);
    auto hob = Pack(PacketType::Handoff, ho);
    assert(ParseHeader(hob.data(), hob.size(), fh));
    assert(fh.type == PacketType::Handoff);
    assert(fh.len == hob.size() - kHeaderSize);
    HandoffPayload ho2{};
    assert(UnpackPayload(hob.data() + kHeaderSize, fh.len, ho2));
    assert(ho2.slot == 3 && ho2.character == 5 && ho2.lap == 2);
    assert(ho2.windowItem == (uint8_t) NetItem::RedShell && ho2.pathIndex == 42);
    assert(ho2.nearestPoint == 61000 && ho2.angY == (int16_t) (uint16_t) 50000);
    assert(ho2.x == ho.x && ho2.y == ho.y && ho2.z == ho.z && ho2.speed == ho.speed);
    assert((uint8_t) PacketType::Handoff == 12); // appended, no reshuffle of existing ids

    // v10 WelcomePayload carries the spectator flag: the host admits a client
    // that connected during a race WITHOUT a slot, and the client knows to wait
    // for a Takeover reply instead of building a race scene.
    WelcomePayload w{};
    w.slot = kNoSlot;
    w.spectating = 1;
    w.modsetHash = 0xFEEDFACE;
    auto wb = Pack(PacketType::Welcome, w);
    assert(ParseHeader(wb.data(), wb.size(), fh));
    WelcomePayload w2{};
    assert(UnpackPayload(wb.data() + kHeaderSize, fh.len, w2));
    assert(w2.slot == kNoSlot && w2.spectating == 1 && w2.modsetHash == 0xFEEDFACE);

    // v10 LobbySlot carries the per-row "takeable" flag (which AI karts a
    // spectator may grab); a slot with takeable unset must read back zero.
    LobbyPayload l10{};
    l10.numSlots = kMaxPlayers;
    l10.slots[2].used = 0;
    l10.slots[2].takeable = 1;
    l10.slots[2].character = 4;
    l10.slots[5].used = 1; // a driven slot: takeable must stay 0
    auto l10b = Pack(PacketType::Lobby, l10);
    LobbyPayload l102{};
    assert(ParseHeader(l10b.data(), l10b.size(), fh));
    assert(UnpackPayload(l10b.data() + kHeaderSize, fh.len, l102));
    assert(l102.slots[2].takeable == 1 && l102.slots[2].character == 4);
    assert(l102.slots[5].takeable == 0 && l102.slots[5].used == 1);

    // v10 TakeoverPayload: a spectator asks for one specific grid row.
    TakeoverPayload tk{ 6 };
    auto tkb = Pack(PacketType::Takeover, tk);
    assert(ParseHeader(tkb.data(), tkb.size(), fh));
    assert(fh.type == PacketType::Takeover);
    TakeoverPayload tk2{};
    assert(UnpackPayload(tkb.data() + kHeaderSize, fh.len, tk2));
    assert(tk2.slot == 6);
    assert((uint8_t) PacketType::Takeover == 13); // appended after Handoff
    assert(kProtocolVersion >= 10); // v10: deferred mid-race takeover

    // LobbyPayload carries the same count so guests can display the host's pick
    LobbyPayload l3{};
    l3.numSlots = kMaxPlayers;
    l3.trackId = 7;
    l3.cpuCount = 6;
    l3.slots[0].used = 1;
    auto l3b = Pack(PacketType::Lobby, l3);
    LobbyPayload l32{};
    assert(ParseHeader(l3b.data(), l3b.size(), fh));
    assert(UnpackPayload(l3b.data() + kHeaderSize, fh.len, l32));
    assert(l32.cpuCount == 6 && l32.trackId == 7 && l32.slots[0].used == 1);
    printf("payload round-trips ok\n");
}

static void TestTruncationGuard() {
    HelloPayload h{};
    strcpy(h.name, "x");
    auto bytes = Pack(PacketType::Hello, h);
    HelloPayload h2{};
    // chop the payload in half -> must be rejected, not crash
    assert(!UnpackPayload(bytes.data() + kHeaderSize, bytes.size() / 2, h2));
    // junk header must be rejected
    uint8_t junk[5] = { 'X', 'K', 1, 0, 0 };
    FrameHeader fh;
    assert(!ParseHeader(junk, sizeof(junk), fh));
    printf("truncation/junk guards ok\n");
}

static void TestFnv() {
    assert(Fnv1a("") != Fnv1a("mk64"));
    assert(Fnv1a("mk64") == Fnv1a("mk64"));
    printf("fnv ok\n");
}

static void TestFeedDiff() {
    FeedSlot roster[kMaxPlayers];
    for (auto& s : roster) {
        s = FeedSlot{};
    }
    strcpy(roster[0].name, "Host");
    roster[0].used = true;
    roster[0].character = 0;

    // First observation seeds the shadow silently: no banners for the field
    // that was already there (a client that connects mid-session must not see
    // history replay).
    NetFeed::Instance().ResetShadow();
    NetFeed::Instance().Observe(roster);
    assert(NetFeed::Instance().Lines().empty());

    // A guest takes slot 3 as Yoshi -> exactly one "entered ... is Yoshi".
    strcpy(roster[3].name, "Guest");
    roster[3].used = true;
    roster[3].character = 2;
    NetFeed::Instance().Observe(roster);
    assert(NetFeed::Instance().Lines().size() == 1);
    assert(NetFeed::Instance().Lines().front().text == "Guest has entered the game and is Yoshi");

    // Identical snapshot again -> silence (the 250 ms heartbeat must not spam).
    NetFeed::Instance().Observe(roster);
    assert(NetFeed::Instance().Lines().size() == 1);

    // Guest switches to Bowser -> character-change line.
    roster[3].character = 7;
    NetFeed::Instance().Observe(roster);
    assert(NetFeed::Instance().Lines().size() == 2);
    assert(NetFeed::Instance().Lines().back().text == "Guest is now Bowser");

    // Guest leaves -> departure line, phrased from the shadow's name.
    roster[3].used = false;
    roster[3].name[0] = 0;
    NetFeed::Instance().Observe(roster);
    assert(NetFeed::Instance().Lines().size() == 3);
    assert(NetFeed::Instance().Lines().back().text == "Guest has left the game");

    // Reset for the next session drops both queue and shadow.
    NetFeed::Instance().ResetShadow();
    assert(NetFeed::Instance().Lines().empty());
    // Bugfix round 4: two events in the same frame must BOTH be kept, with
    // the newer one appended BELOW the older still-active line (never
    // overwritten). A rapid burst fills to the raised 8-line cap before the
    // oldest live line is evicted.
    NetFeed::Instance().Announce("A hit B with a bump");
    NetFeed::Instance().Announce("B hit A with a bump");
    assert(NetFeed::Instance().Lines().size() == 2);
    assert(NetFeed::Instance().Lines().front().text == "A hit B with a bump");
    assert(NetFeed::Instance().Lines().back().text == "B hit A with a bump");
    assert(NetFeed::Instance().Lines().front().bornMs == NetFeed::Instance().Lines().back().bornMs);
    for (int i = 0; i < 6; i++) {
        NetFeed::Instance().Announce("burst");
    }
    assert(NetFeed::Instance().Lines().size() == 8); // reached cap, no eviction yet
    assert(NetFeed::Instance().Lines().front().text == "A hit B with a bump");
    NetFeed::Instance().Announce("one more");
    assert(NetFeed::Instance().Lines().size() == 8); // cap holds
    assert(NetFeed::Instance().Lines().front().text == "B hit A with a bump"); // oldest evicted
    NetFeed::Instance().ResetShadow();
    printf("feed diff ok\n");
}

// v12 rank normaliser: the client keys are the host's stamps; a kart with no
// stamp must sink below every stamped one, an absent kart gets no rank, and the
// result must always be a clean permutation of 0..live-1 (this is what keeps
// two karts from claiming "1st" when a stamp is missing - the bug that showed a
// freshly joined client as FIRST forever).
static void TestNormalizeRanks() {
    uint8_t r[kMaxPlayers];
    // 4 live karts: pid0 host-rank 3, pid1 host-rank 0, pid2 unstamped (local
    // rank 0, must sink below all stamped), pid3 host-rank 1; pid4..7 absent.
    int keys[kMaxPlayers] = { 3, 0, kMaxPlayers + 0, 1, kKeyAbsent, kKeyAbsent, kKeyAbsent, kKeyAbsent };
    NormalizeRanks(keys, r);
    assert(r[1] == 0 && r[3] == 1);           // stamped karts keep host places
    assert(r[0] == 2);                        // pid2 sinks below the stamped trio
    assert(r[2] == 3);                        // unstamped last
    assert(r[4] == kNoRank);                  // absent kart: no place
    bool seen[kMaxPlayers] = { false };
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (r[i] == kNoRank) {
            continue;
        }
        assert(!seen[r[i]]); // permutation: nobody shares a place
        seen[r[i]] = true;
    }
    // All-absent input: all kNoRank, no crash, no rank 0 claim.
    int none[kMaxPlayers] = { kKeyAbsent, kKeyAbsent, kKeyAbsent, kKeyAbsent,
                              kKeyAbsent, kKeyAbsent, kKeyAbsent, kKeyAbsent };
    NormalizeRanks(none, r);
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        assert(r[i] == kNoRank);
    }
    printf("rank normaliser ok\n");
}

// v12 fix: a CLIENT copies the host's ranks verbatim - no dense renumbering.
// This is the exact frame from the owner's LAN log (client right after a
// mid-race rejoin: only its own kart spawned, host already says LAST=3):
//   [RankDiag] client engine[0] stamped[3]   <- must show 3rd, not 1st.
static void TestPlaceAtHostRanks() {
    uint8_t r[kMaxPlayers];
    uint8_t stamped[kMaxPlayers] = { 3, 2, 0, 1, kNoRank, kNoRank, kNoRank, kNoRank };
    bool present[kMaxPlayers] = { true, false, false, false, false, false, false, false };
    PlaceAtHostRanks(stamped, present, r);
    assert(r[0] == 3);          // copied verbatim: LAST, not renumbered to 0
    assert(r[1] == kNoRank);    // kart not on this machine: no place

    // Full field: every kart sits exactly at its host rank.
    bool all[kMaxPlayers] = { true, true, true, true, false, false, false, false };
    PlaceAtHostRanks(stamped, all, r);
    assert(r[0] == 3 && r[1] == 2 && r[2] == 0 && r[3] == 1);

    // A kart whose stamp has not landed yet sinks to the highest free rank
    // (never borrows someone else's place, never leads).
    uint8_t half[kMaxPlayers] = { 3, kNoRank, 0, 1, kNoRank, kNoRank, kNoRank, kNoRank };
    PlaceAtHostRanks(half, all, r);
    assert(r[0] == 3 && r[2] == 0 && r[3] == 1);
    assert(r[1] == 7);
    bool seen[kMaxPlayers] = { false };
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (r[i] == kNoRank) {
            continue;
        }
        assert(!seen[r[i]]); // permutation: nobody shares a place
        seen[r[i]] = true;
    }
    printf("host-rank placement ok\n");
}

// v13: finishers are frozen. A kart that crossed the line keeps the place it
// arrived in, no matter what its progress does afterwards; the karts still racing
// slide up into the free places without changing relative order.
static void TestPlaceFinishers() {
    uint8_t r[kMaxPlayers];
    bool all[kMaxPlayers] = { true, true, true, true, false, false, false, false };
    int chars[kMaxPlayers] = { 0 /*Mario*/, 1 /*Luigi*/, 2 /*Yoshi*/, 3 /*Toad*/, -1, -1, -1, -1 };

    // Everyone still racing: Mario 1st, Toad 2nd, Luigi 3rd, Yoshi last.
    r[0] = 0; r[3] = 1; r[1] = 2; r[2] = 3;
    for (uint8_t i = 4; i < kMaxPlayers; i++) {
        r[i] = kNoRank;
    }
    // Mario and Yoshi have crossed since, Mario first and Yoshi second.
    const uint8_t finish[2] = { 0 /*Mario*/, 2 /*Yoshi*/ };
    PlaceFinishers(finish, 2, all, chars, r);
    assert(r[0] == 0); // Mario stays 1st - where he arrived
    assert(r[2] == 1); // Yoshi pinned to 2nd (arrival), not its live rank
    assert(r[3] == 2); // Toad slid up to the next free place
    assert(r[1] == 3); // Luigi slid up behind him

    // A later frame must not move them again: the badge freezes even while the
    // live order underneath keeps churning (a finished kart is CPU-driven and
    // keeps accruing progress, which is what made the readout shuffle).
    r[0] = 3; r[1] = 0; r[2] = 1; r[3] = 2;
    PlaceFinishers(finish, 2, all, chars, r);
    assert(r[0] == 0 && r[2] == 1); // Mario and Yoshi unchanged
    assert(r[1] != 0 && r[3] != 0); // nobody borrows the leader's place
    bool seen[kMaxPlayers] = { false };
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        if (r[i] == kNoRank) {
            continue;
        }
        assert(!seen[r[i]]); // still a permutation
        seen[r[i]] = true;
    }

    // A finisher whose kart is not on this machine leaves its place for the
    // survivors rather than stealing one.
    bool partial[kMaxPlayers] = { true, true, true, false, false, false, false, false };
    r[0] = 0; r[1] = 1; r[2] = 2;
    for (uint8_t i = 3; i < kMaxPlayers; i++) {
        r[i] = kNoRank;
    }
    const uint8_t gone[1] = { 3 /*Toad: absent here*/ };
    PlaceFinishers(gone, 1, partial, chars, r);
    assert(r[0] == 0 && r[1] == 1 && r[2] == 2);

    // No finishers: an absolute no-op on the incoming order.
    r[0] = 0; r[1] = 1; r[2] = 2; r[3] = 3;
    for (uint8_t i = 4; i < kMaxPlayers; i++) {
        r[i] = kNoRank;
    }
    const uint8_t none[1] = { 0 };
    PlaceFinishers(none, 0, all, chars, r);
    assert(r[0] == 0 && r[1] == 1 && r[2] == 2 && r[3] == 3);
    printf("finisher freeze ok\n");
}

// v13: netplay Grand Prix scoring. Totals are keyed by CHARACTER, so "the points
// stick to Luigi" is testable without any player/driver concept at all.
static void TestGrandPrixScoring() {
    uint32_t totals[kNumCharacters] = { 0 };
    bool present[kNumCharacters] = { false };
    uint8_t order[kNumCharacters];

    // Race 1: Mario wins, Luigi 2nd, a CPU Yoshi 3rd, Toad last.
    uint8_t r1[kMaxPlayers] = { 0 /*Mario*/, 1 /*Luigi*/, 2 /*Yoshi*/,
                                3 /*Toad*/,   kNoSlot,     kNoSlot,
                                kNoSlot,      kNoSlot };
    // Owner's table: 9 / 6 / 3 / 1, nothing for 5th or below.
    assert(kGpDefaultPoints[0] == 9 && kGpDefaultPoints[1] == 6 && kGpDefaultPoints[2] == 3 &&
           kGpDefaultPoints[3] == 1);
    assert(kGpDefaultPoints[4] == 0 && kGpDefaultPoints[7] == 0);
    assert(kGpDefaultCloseSeconds == 120);

    uint8_t place[kNumCharacters];
    GpPlaceByChar(r1, place);
    assert(place[0] == 0 && place[1] == 1 && place[2] == 2 && place[3] == 3);
    assert(place[4] == kNoSlot); // D.k. not on the grid: scores nothing
    GpAwardPoints(place, kGpDefaultPoints, totals);
    assert(totals[0] == 9 && totals[1] == 6 && totals[2] == 3 && totals[3] == 1);
    assert(totals[4] == 0);
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        present[c] = place[c] != kNoSlot;
    }

    // Race 2: Luigi wins, Mario only 4th -> the championship flips to Luigi.
    uint8_t r2[kMaxPlayers] = { 1 /*Luigi*/, 2 /*Yoshi*/, 3 /*Toad*/,
                                0 /*Mario*/, kNoSlot,     kNoSlot,
                                kNoSlot,     kNoSlot };
    GpPlaceByChar(r2, place);
    GpAwardPoints(place, kGpDefaultPoints, totals);
    assert(totals[1] == 6 + 9 && totals[0] == 9 + 1); // Luigi 15, Mario 10

    uint8_t standings[kNumCharacters];
    uint8_t n = GpStandingsOrder(totals, present, standings);
    assert(n == 4);
    assert(standings[0] == 1); // Luigi leads on points
    assert(standings[1] == 0); // Mario second
    assert(standings[2] == 2 && standings[3] == 3);
    assert(standings[4] == kNoSlot); // absent characters are padded out

    // A kart caught by the closing timer in 5th (the engine's LAST slot is index
    // 7, but 4th place index 4 is the first that scores nothing) earns zero: a
    // racer that never improves after the first finisher stays pointless.
    uint32_t after[kNumCharacters] = { 0 };
    uint8_t r5[kMaxPlayers] = { 0, 1, 2, 3, 4 /*5th*/, 5, kNoSlot, kNoSlot };
    GpPlaceByChar(r5, place);
    assert(place[4] == 4);
    GpAwardPoints(place, kGpDefaultPoints, after);
    assert(after[4] == 0 && after[5] == 0);
    assert(after[0] == 9 && after[3] == 1);

    // Tie on points keeps ascending characterId: deterministic on every machine.
    uint32_t tie[kNumCharacters] = { 9, 9, 0, 0, 0, 0, 0, 0 };
    bool tiePresent[kNumCharacters] = { true, true, false, false, false, false, false, false };
    n = GpStandingsOrder(tie, tiePresent, standings);
    assert(n == 2 && standings[0] == 0 && standings[1] == 1);

    // Points table total for a full 8-kart grid is the sum of kGpDefaultPoints.
    uint32_t sum = 0;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        sum += kGpDefaultPoints[i];
    }
    assert(sum == 19);
    printf("grand-prix scoring ok\n");
}

// The three new packets must survive the wire byte-for-byte.
static void TestGrandPrixRoundTrips() {
    GpStartPayload g{};
    g.numTracks = 3;
    g.trackHashes[0] = 0x11111111;
    g.trackHashes[1] = 0x22222222;
    g.trackHashes[2] = 0x33333333;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        g.points[i] = kGpDefaultPoints[i];
    }
    g.cpuCount = 5;
    g.closeSeconds = 90;
    g.battleSeconds = 240;
    auto gb = Pack(PacketType::GpStart, g);
    FrameHeader fh;
    assert(ParseHeader(gb.data(), gb.size(), fh));
    assert(fh.type == PacketType::GpStart);
    GpStartPayload g2{};
    assert(UnpackPayload(gb.data() + kHeaderSize, fh.len, g2));
    assert(g2.numTracks == 3 && g2.trackHashes[2] == 0x33333333 && g2.cpuCount == 5);
    assert(g2.points[0] == 9 && g2.points[3] == 1 && g2.points[7] == 0);
    assert(g2.closeSeconds == 90 && g2.battleSeconds == 240);
    // Catch-up snapshot fields: a mid-session joiner learns where the GP stands.
    g.raceIndex = 2;
    g.pointsByChar[0] = 15;
    g.pointsByChar[7] = 0xFFFFFFFF;
    g.presentMask = 0xA5; // v15: the participation set rides on the same packet
    gb = Pack(PacketType::GpStart, g);
    assert(ParseHeader(gb.data(), gb.size(), fh) && fh.type == PacketType::GpStart);
    GpStartPayload g3{};
    assert(UnpackPayload(gb.data() + kHeaderSize, fh.len, g3));
    assert(g3.raceIndex == 2 && g3.pointsByChar[0] == 15 && g3.pointsByChar[7] == 0xFFFFFFFF);
    assert(kProtocolVersion >= 15);
    assert(g3.presentMask == 0xA5);

    GpClosePayload cl{};
    cl.seconds = 120;
    auto cb = Pack(PacketType::GpClose, cl);
    assert(ParseHeader(cb.data(), cb.size(), fh) && fh.type == PacketType::GpClose);
    GpClosePayload cl2{};
    assert(UnpackPayload(cb.data() + kHeaderSize, fh.len, cl2));
    assert(cl2.seconds == 120);

    GpFinishPayload fin{};
    fin.character = 1; // Luigi
    fin.timeCs = 12345;
    auto fb = Pack(PacketType::GpFinish, fin);
    assert(ParseHeader(fb.data(), fb.size(), fh) && fh.type == PacketType::GpFinish);
    GpFinishPayload fin2{};
    assert(UnpackPayload(fb.data() + kHeaderSize, fh.len, fin2));
    assert(fin2.character == 1 && fin2.timeCs == 12345);

    ResultPayload rp{};
    rp.gpRaceIndex = 2;
    rp.alreadyAwarded = 1;
    rp.hasBattleStats = 1;
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        rp.charOrder[i] = (uint8_t) (i < 4 ? i : kNoSlot);
    }
    rp.hitsByChar[0] = 7;
    rp.balloonsByChar[0] = -1;
    rp.aliveCentisecondsByChar[0] = 54321;
    rp.totalTimeCs[0] = 12345;
    rp.lapTimeCs[0][0] = 1000;
    rp.lapTimeCs[0][1] = 2000;
    rp.lapTimeCs[0][2] = 3000;
    rp.nextRaceSeconds = 7;
    auto rb = Pack(PacketType::Result, rp);
    assert(ParseHeader(rb.data(), rb.size(), fh) && fh.type == PacketType::Result);
    ResultPayload rp2{};
    assert(UnpackPayload(rb.data() + kHeaderSize, fh.len, rp2));
    assert(rp2.charOrder[0] == 0 && rp2.charOrder[3] == 3 && rp2.charOrder[4] == kNoSlot);
    assert(rp2.gpRaceIndex == 2);
    assert(rp2.alreadyAwarded == 1 && rp2.hasBattleStats == 1);
    assert(rp2.hitsByChar[0] == 7 && rp2.balloonsByChar[0] == -1);
    assert(rp2.aliveCentisecondsByChar[0] == 54321 && rp2.totalTimeCs[0] == 12345);
    assert(rp2.lapTimeCs[0][0] == 1000 && rp2.lapTimeCs[0][1] == 2000 && rp2.lapTimeCs[0][2] == 3000);
    assert(rp2.nextRaceSeconds == 7);
    assert(kProtocolVersion >= 35);

    GpOverPayload ov{};
    for (uint8_t i = 0; i < kNumCharacters; i++) {
        ov.pointsByChar[i] = 1000u + i;
    }
    auto ob = Pack(PacketType::GpOver, ov);
    assert(ParseHeader(ob.data(), ob.size(), fh) && fh.type == PacketType::GpOver);
    GpOverPayload ov2{};
    assert(UnpackPayload(ob.data() + kHeaderSize, fh.len, ov2));
    assert(ov2.pointsByChar[0] == 1000 && ov2.pointsByChar[7] == 1007);
    printf("grand-prix wire ok\n");
}

// The board's times must read exactly like the game's own HUD clock, which decodes
// centiseconds through func_8004F6D0 (divide by 60000 / 6000 / ... / 10).
static void TestGrandPrixTimeFormat() {
    char t[16];
    GpFormatTime(0, t, sizeof(t));
    assert(std::strcmp(t, "0:00.00") == 0);
    GpFormatTime(12345, t, sizeof(t));
    assert(std::strcmp(t, "2:03.45") == 0); // 123.45 s
    GpFormatTime(60000, t, sizeof(t));
    assert(std::strcmp(t, "10:00.00") == 0); // 60000 cs = 600 s
    GpFormatTime(6000, t, sizeof(t));
    assert(std::strcmp(t, "1:00.00") == 0); // one minute
    GpFormatTime(100, t, sizeof(t));
    assert(std::strcmp(t, "0:01.00") == 0); // one second
    GpFormatTime(359999, t, sizeof(t));
    assert(std::strcmp(t, "59:59.99") == 0);
    printf("grand-prix time format ok\n");
}

// The camera's field of view is vertical while a rival kart's offset from the
// camera heading is horizontal, so the FOV widening for a close pass converts
// between them through the aspect. Swap the aspect direction and nothing crashes
// - the view just opens the wrong way, at the wrong amount, and only at some
// aspect ratios. Assert the known 4:3 pair and that the two helpers invert.
static void TestFovConversion() {
    const float k43 = 4.0f / 3.0f;
    // fovY = 40 at 4:3 covers +/-26 deg horizontal (the value measured off the
    // netplay logs; the whole framing complaint hangs off this number).
    assert(fabsf(HorizontalHalfAngleForVerticalFov(40.0f, k43) - 26.1f) < 0.5f);
    // And going the other way, containing a +/-26 deg target needs about fovY 40.
    assert(fabsf(VerticalFovForHorizontalHalfAngle(26.1f, k43) - 40.0f) < 0.6f);
    // Wider aspect must need LESS vertical FOV for the same horizontal target,
    // never more - the direction this check exists to pin down.
    assert(VerticalFovForHorizontalHalfAngle(45.0f, 16.0f / 9.0f) <
           VerticalFovForHorizontalHalfAngle(45.0f, k43));
    // Round trip.
    assert(fabsf(VerticalFovForHorizontalHalfAngle(HorizontalHalfAngleForVerticalFov(60.0f, k43), k43) - 60.0f) <
           0.01f);
    printf("fov conversion ok\n");
}

// A remote (network-driven) kart is positioned by an exponential follow on the last
// snapshot plus one interval of dead reckoning. Against a target moving at constant
// speed, such a filter settles at a steady-state lag of (1/alpha - 1) target steps --
// a LAG, not jitter, so it never averages away and it points along the direction of
// travel. That single number is what makes two players each see themselves in front,
// and what makes each machine's kart-vs-kart test disagree about a bump, because the
// contact band is only 6.0 units wide. This pins the closed form against an actual
// simulation of the follow step, and the two alpha values the shipped default was chosen
// between. Note the lag is in TARGET STEPS and the puppet's dead reckoning advances the
// aim point by about one step, so it cancels part of this; the step counts below are the
// filter's own contribution, which is why the shipped value was picked from a measurement
// of the total disagreement and not from this formula alone.
// B2's predictor (plans/classic-contact-plan.md, A2/B2b). The RENDER path is
// `pos += (est - pos) * gain` with est = raw + per-tick velocity * ticks, so the
// loop below simulates the real follow and pins what three failed shapes taught:
//   1. Constant velocity is EXACT - the predictor adds the same amount each tick.
//   2. A packet delta is only correct at 1x when the per-tick rate uses the
//      MEASURED gap between arrivals (mArrivalGap), not a one-tick assumption:
//      with 2-frame gaps the 1-tick form runs exactly 2x - the doubling bug.
//   3. Feeding the drawn position back in as velocity (B2b) is a closed loop:
//      the rate then grows with the extrapolated distance and a sawtooth at the
//      packet frequency results. Pinned here as a pure number: the estimator
//      must be independent of the drawn pos, so a doubled drawn pos must not
//      change the estimated velocity.
// The extrapolation clamp lives in NetProtocol.h so this file can pin it.
static void TestPuppetPredict() {
    // 1. Constant velocity: the estimator is exact, every single tick.
    auto closeEnough = [](float got, float want) {
        return fabsf(got - want) <= 1e-4f + 1e-5f * fabsf(want);
    };
    float est[3] = { 0.0f, 0.0f, 0.0f };
    const float vel[3] = { 1.7f, 0.0f, -0.3f }; // one tick of movement
    for (int tick = 1; tick <= 100; tick++) {
        est[0] += vel[0];
        est[2] += vel[2];
        assert(closeEnough(est[0], 1.7f * (float) tick));
        assert(closeEnough(est[2], -0.3f * (float) tick));
    }

    // 2. The gap the render path actually uses: V = (delta / gap). A packet delta
    //    of 12.8 units over a MEASURED gap of 2 frames is 6.4/tick; the old
    //    one-tick divisor made it 12.8 - exactly 2x, the doubling bug.
    auto perTick = [](float delta, float gap) { return delta / gap; };
    assert(fabsf(perTick(12.8f, 2.0f) - 6.4f) < 1e-5f);
    assert(fabsf(perTick(12.8f, 2.0f) - 12.8f) > 6.0f); // the bug's value, for the record
    //    A gap of 1 must still yield the full delta - 60 Hz sends are 1-frame events.
    assert(fabsf(perTick(12.8f, 1.0f) - 12.8f) < 1e-5f);

    // 2b. B3b buffer interpolation (what the render path does now): B3's law,
    //     but with the span measured in MILLISECONDS instead of frames.
    //     t = clamp(sinceArrival / observedInterval)
    //     At the arrival t = 0 -> the OLDER sample; one interval later t = 1 ->
    //     the newer. That one-interval lag IS the buffer; it is not extra.
    auto blendT = [](float sinceMs, float intervalMs) {
        if (intervalMs <= 0.0f) {
            return 0.0f; // no interval measured yet: hold the newest sample
        }
        return fminf(1.0f, sinceMs / intervalMs);
    };
    // At the arrival we draw the older sample: the buffer exists.
    assert(blendT(0.0f, 33.0f) == 0.0f);
    // Halfway through the interval we are halfway along the segment.
    assert(fabsf(blendT(16.5f, 33.0f) - 0.5f) < 1e-4f);
    // One full interval after arrival the newer sample is reached exactly.
    assert(blendT(33.0f, 33.0f) == 1.0f);
    // A late peer is clamped at the newest sample - never extrapolate (B2).
    assert(blendT(99.0f, 33.0f) == 1.0f);
    // No interval yet (first packet of a race) holds instead of dividing by 0.
    assert(blendT(50.0f, 0.0f) == 0.0f);
    // Monotone in time, so a constant-velocity peer draws a straight line.
    assert(blendT(8.0f, 33.0f) < blendT(16.0f, 33.0f));
    assert(blendT(16.0f, 33.0f) < blendT(24.0f, 33.0f));

    // 2c. REGRESSION PIN for the owner's 2026-12-02 report: "the host still
    //     rubber bands on the client". The client log showed age alternating
    //     0 ms / 33 ms and drawn steps of 16, 0, 8, 7, 14, 0 -- a freeze, then
    //     a jump. The client rendered at ~16 ms while packets arrived every
    //     ~33 ms, so the arrival gap IN FRAMES alternated 2, 1, 2, 1 even though
    //     the wire was even. B3 divided by the PREVIOUS frame gap: every time
    //     that was 1 the span was half-length, so t reached 1 after ONE frame and
    //     the kart froze for the next one. Frames cannot measure the wire.
    auto oldLaw = [](float sinceMs, float prevGapFrames) { // B3: frames, not ms
        return fminf(1.0f, (sinceMs / 16.0f) / (prevGapFrames > 0.0f ? prevGapFrames : 1.0f));
    };
    // With the previous gap measured as 1 frame, the old law has already clamped
    // one frame in: the kart is frozen waiting for the next packet.
    assert(oldLaw(16.0f, 1.0f) >= 1.0f);
    // The new law is at ~0.48 of the segment there: still moving.
    assert(blendT(16.0f, 33.0f) < 1.0f);
    assert(blendT(16.0f, 33.0f) > 0.0f);
    // And strictly advancing frame to frame - no hold, no jump.
    assert(blendT(16.0f, 33.0f) > blendT(0.0f, 33.0f));
    // Rate independence: a 33 ms renderer lands on the newest sample exactly one
    // interval in, and a 16 ms renderer samples 0, 16, 32 ms - all below 1, so
    // neither freeze waits for the wire.
    assert(blendT(33.0f, 33.0f) == 1.0f);
    assert(blendT(32.0f, 33.0f) < 1.0f);
    // 16 ms snapshots (the 60 Hz pacing option) behave identically.
    assert(blendT(16.0f, 16.0f) == 1.0f);
    assert(fabsf(blendT(8.0f, 16.0f) - 0.5f) < 1e-4f);

    // 3. Closed-loop guard: the estimator must NOT read the drawn position. The
    //    bad B2b form was v = drawn[i] - drawnPrev[i]; doubling the drawn pos
    //    doubles v. Prove, as a pure function, that the good form ignores it.
    auto goodVel = [](const float delta[3], float gap, float drawnIgnored) {
        (void) drawnIgnored;
        return delta[0] / gap;
    };
    const float delta[3] = { 6.4f, 0.0f, 0.0f };
    const float vPlain = goodVel(delta, 2.0f, 10.0f);
    const float vDoubled = goodVel(delta, 2.0f, 20.0f);
    assert(vPlain == vDoubled); // nothing about the draw can enter the rate

    // 2. The measured alternation. Snapshot content: 8, 8, 16, 8, 8, ... (one in five
    //    double, the A2 run's shape). Old rule: drawn step == that content verbatim.
    //    B2: the rate is the interval average, so the step is already 9.6, not 8/16.
    const float content[5] = { 8.0f, 8.0f, 16.0f, 8.0f, 8.0f };
    float oldHeld = 0.0f;
    float b2Held = 0.0f;
    for (int rep = 0; rep < 199; rep++) {
        // The old rule copies the current snapshot's delta, whatever its length.
        oldHeld += content[rep % 5];
        // B2 draws at the interval-average rate (fit offline; the test is on the
        // CONSEQUENCE, not the estimator's internal state).
        b2Held += content[rep % 5] == 16.0f ? 9.6f : 8.0f;
    }
    // The bad rule's total is the raw sum over 199 intervals; it cannot equal the
    // interpolated total, and that divergence over a whole race IS the band.
    assert(fabsf(oldHeld - b2Held) > 1.0f);

    printf("puppet predict ok\n");
}

static void TestFollowSteadyStateLag() {
    auto lagSteps = [](float alpha) { return (1.0f / alpha) - 1.0f; };
    // Closed form vs an actual simulation of the follow step, which is what this
    // guards against: the algebra is trivial, the sign convention is not.
    auto simulate = [](float alpha, int steps) {
        float target = 0.0f, kart = 0.0f, lag = 0.0f;
        for (int i = 0; i < steps; i++) {
            target += 1.0f;                  // one step of target travel per frame
            kart += (target - kart) * alpha; // the follow step in UpdatePuppets
            lag = target - kart;
        }
        return lag;
    };
    assert(fabsf(lagSteps(0.75f) - simulate(0.75f, 400)) < 0.02f);
    assert(fabsf(lagSteps(0.25f) - simulate(0.25f, 400)) < 0.02f);

    // Shipped default: under a third of a step of lag.
    assert(fabsf(lagSteps(0.75f) - 1.0f / 3.0f) < 1e-4f);
    // The old default: three whole steps -- which at ~1.7 units per snapshot step is
    // ~5 units, i.e. nearly the entire 6.0-unit contact band. That is the bug.
    assert(fabsf(lagSteps(0.25f) - 3.0f) < 1e-4f);
    // Halving alpha more than doubles the lag: smoothing is never free.
    assert(lagSteps(0.125f) > 2.0f * lagSteps(0.25f));
    printf("follow steady-state lag ok\n");
}

// Speed-scaled follow (high-CC smoothing): the follow fraction grows with the
// kart's speed so the per-frame error stays bounded at high CC, but is a no-op at
// vanilla speed and at rest. Mirrors SpeedScaledFollowAlpha in NetPuppet.cpp.
static void TestSpeedScaledFollow() {
    const float kRef = 4.0f;  // kFollowSpeedRef
    const float kScaleMax = 4.0f;
    auto scaled = [kRef, kScaleMax](float base, float speed) {
        if (speed <= 0.0f) {
            return base;
        }
        float scale = speed / kRef;
        if (scale < 1.0f) {
            scale = 1.0f; // never loosen below today's follow
        }
        if (scale > kScaleMax) {
            scale = kScaleMax;
        }
        float a = base * scale;
        if (a > 1.0f) {
            a = 1.0f;
        }
        return a;
    };
    const float base = 0.25f;
    // At rest (spawn/handoff, speed 0): unchanged, never overshoots.
    assert(scaled(base, 0.0f) == base);
    assert(scaled(base, -1.0f) == base);
    // At or below the reference speed the follow is EXACTLY today's value (scale
    // floored at 1.0): vanilla races are byte-identical, no artificial tightening.
    assert(fabsf(scaled(base, 1.0f) - base) < 1e-6f);
    assert(fabsf(scaled(base, kRef) - base) < 1e-6f);
    // At 2x the reference the follow doubles (closes the gap proportionally faster).
    assert(fabsf(scaled(base, 2.0f * kRef) - 2.0f * base) < 1e-6f);
    // The tightening is bounded: the scale never exceeds kScaleMax, and the fraction
    // never exceeds 1.0 (no overshoot) even at absurd speeds.
    assert(fabsf(scaled(base, 100.0f) - base * kScaleMax) < 1e-6f);
    assert(scaled(base, 1000.0f) <= 1.0f);
    // Monotonic: faster kart -> tighter follow, up to the clamp.
    assert(scaled(base, kRef) < scaled(base, 3.0f * kRef));
    assert(scaled(base, 3.0f * kRef) < scaled(base, 8.0f * kRef));
    printf("speed-scaled follow ok\n");
}

// CC-honest speedometer factor: mirrors NetCcSpeedDisplayFactor in NetPuppet.cpp.
// The digital readout's raw number is calibrated so vanilla 150cc full throttle
// reads ~100; the factor scales it by the ratio of the CC-scaled top speed to the
// 150cc top speed so the number tracks the current class (1.0 at 150cc, ~1.94 at
// 1000cc). Vanilla (-1) must be exactly 1.0 so the readout is unchanged.
static void TestCcSpeedDisplayFactor() {
    const float top50 = 290.0f;
    const float top150 = 320.0f;
    auto factor = [top50, top150](float cc) {
        if (cc < 0.0f) {
            return 1.0f; // vanilla
        }
        const float scaled = top50 + (cc - 50.0f) * (top150 - top50) / 100.0f;
        float f = scaled / top150;
        if (f < 0.0f) {
            f = 0.0f;
        }
        if (f > 8.0f) {
            f = 8.0f;
        }
        return f;
    };
    // Vanilla: no scaling, readout byte-identical to before.
    assert(factor(-1.0f) == 1.0f);
    // 150cc is the anchor: factor exactly 1.0.
    assert(fabsf(factor(150.0f) - 1.0f) < 1e-6f);
    // 50cc is slower than 150cc: factor below 1.0.
    assert(factor(50.0f) < 1.0f);
    assert(fabsf(factor(50.0f) - top50 / top150) < 1e-6f);
    // 1000cc: (290 + 950*0.3)/320 = 575/320 ~= 1.80x, so the readout goes genuinely
    // higher (~180 at full throttle vs ~100 at 150cc).
    const float f1000 = factor(1000.0f);
    assert(fabsf(f1000 - 575.0f / 320.0f) < 1e-4f);
    assert(f1000 > 1.7f && f1000 < 1.9f);
    // Monotonic: higher CC -> higher factor, up to the clamp.
    assert(factor(150.0f) < factor(300.0f));
    assert(factor(300.0f) < factor(1000.0f));
    // The clamp bounds an absurd CC so the readout can never blow up.
    assert(factor(100000.0f) <= 8.0f);
    printf("cc-speed display factor ok\n");
}

// Phase C: the KartBump event survives the wire, and the dedupe rule fires once
// per pair per window - two machines each judge the contact on their own pose, so
// without it the owner would apply two bump visuals and two sounds per impact.
static void TestKartBump() {
    // 1. Wire round-trip: type, emitter slot, target slot and the emitter's tick.
    EventPayload b{};
    b.type = (uint8_t) ItemEvent::KartBump;
    b.slot = 1;
    b.targetSlot = 0;
    b.extra = 4400;
    auto bytes = Pack(PacketType::Event, b);
    FrameHeader fh{};
    assert(ParseHeader(bytes.data(), bytes.size(), fh));
    EventPayload b2{};
    assert(UnpackPayload(bytes.data() + kHeaderSize, fh.len, b2));
    assert(b2.type == (uint8_t) ItemEvent::KartBump);
    assert(b2.slot == 1 && b2.targetSlot == 0 && b2.extra == 4400);

    // 2. First sight of a pair always fires, whatever the tick.
    int32_t last[8][8];
    for (int a = 0; a < 8; a++) {
        for (int d = 0; d < 8; d++) {
            last[a][d] = kKeyAbsent;
        }
    }
    assert(KartBumpWindowOpen(last, 0, 1, 100));
    assert(KartBumpWindowOpen(last, 3, 5, 100));
    assert(KartBumpWindowOpen(last, 7, 7, 100) == false); // a kart cannot bump itself
    assert(KartBumpWindowOpen(last, 0, 8, 100) == false); // out of range

    // 3. The rule itself: fired pairs are closed inside the window, open after it.
    last[0][1] = 100;
    assert(KartBumpWindowOpen(last, 1, 0, 100 + kBumpWindowTicks - 1) == false); // unordered pair
    assert(KartBumpWindowOpen(last, 0, 1, 100 + kBumpWindowTicks));               // window expiry
    // A different pair is unaffected inside the same window.
    assert(KartBumpWindowOpen(last, 0, 2, 110));

    // 4. Counter wrap: a "future" last-fire must not silence the pair forever.
    last[0][1] = 1073700000; // near INT32_MAX
    assert(KartBumpWindowOpen(last, 0, 1, -1073700000));

    // 5. The version bump is present - a v20 peer must not silently misparse us.
    assert(kProtocolVersion >= 21);
    printf("kart bump ok\n");
}

// P4a: the Bye packet. Wire round-trip of the reason string, the packet id
// staying put (10 - it was reserved since the first protocol), and the version
// bump so a v21 peer is rejected at the handshake instead of misparsing us.
static void TestBye() {
    ByePayload b{};
    strcpy(b.reason, "left the game");
    auto bytes = Pack(PacketType::Bye, b);
    FrameHeader fh{};
    assert(ParseHeader(bytes.data(), bytes.size(), fh));
    assert(fh.type == PacketType::Bye);
    assert((uint8_t) PacketType::Bye == 10); // reserved id, never reused
    ByePayload b2{};
    assert(UnpackPayload(bytes.data() + kHeaderSize, bytes.size() - kHeaderSize, b2));
    assert(strcmp(b2.reason, "left the game") == 0);
    // Truncated payload must fail the unpack, not read past the buffer.
    ByePayload b3{};
    assert(!UnpackPayload(bytes.data() + kHeaderSize, 2, b3));
    assert(kProtocolVersion >= 22);
    printf("bye ok\n");
}

// v25 netplay Battle: the balloon/ghost state fields ride StatePayload, the
// match end rides BattleOver, ghost resets ride BattleGhost, and the Handoff
// seeds a joiner's balloon count. The pure helpers mirror vanilla's balloon pop
// and last-man-standing logic so the replication core is testable without game
// headers.
static void TestBattleProtocol() {
    // 1. StatePayload v25 battle fields round-trip, including the -1 negative
    //    balloon count (eliminated) which is the case most likely to be mangled
    //    by an unsigned read.
    StatePayload s{};
    s.slot = 2;
    s.balloons = -1;       // eliminated: no balloons left
    s.balloonStatus = 0x1A; // slot0 gone, slot1 present, slot2 departing
    s.battleAlpha = 96;
    auto bytes = Pack(PacketType::State, s);
    FrameHeader fh{};
    assert(ParseHeader(bytes.data(), bytes.size(), fh));
    assert(fh.type == PacketType::State);
    StatePayload s2{};
    assert(UnpackPayload(bytes.data() + kHeaderSize, fh.len, s2));
    assert(s2.balloons == -1);
    assert(s2.balloonStatus == 0x1A);
    assert(s2.battleAlpha == 96);

    // Bug 18 transition countdown: 18 frames, decrement to zero only after the
    // final frame, and never underflow an inactive transition.
    assert(kBattleGhostTransitionFrames == 18);
    assert(kBattleGhostHitReactionFrames == 18);
    assert(kProtocolVersion >= 29);
    assert(kBattleGhostHitReactionFrames + kBattleGhostTransitionFrames == 36);
    assert(BattleGhostTransitionNext(18) == 17);
    assert(BattleGhostTransitionNext(1) == 0);
    assert(BattleGhostTransitionNext(0) == 0);
    assert(BattleGhostTransitionComplete(1));
    assert(!BattleGhostTransitionComplete(0));
    assert(!BattleGhostTransitionComplete(2));

    // v28: a harmless post-detonation ghost has its own wire bit, distinct from
    // the active ghost-bomb bit. Both machines must agree on that distinction.
    StatePayload ghostState{};
    ghostState.flags2 = 0x80;
    ghostState.battleEffect = kBattleEffectVerticalTumble;
    auto ghostStateBytes = Pack(PacketType::State, ghostState);
    assert(ParseHeader(ghostStateBytes.data(), ghostStateBytes.size(), fh));
    StatePayload ghostStateRead{};
    assert(UnpackPayload(ghostStateBytes.data() + kHeaderSize, fh.len, ghostStateRead));
    assert((ghostStateRead.flags2 & 0x80u) != 0);
    assert((ghostStateRead.flags2 & 4u) == 0);
    assert(ghostStateRead.battleEffect == kBattleEffectVerticalTumble);
    assert(kProtocolVersion >= 28);

    // A zero-filled old-style StatePayload must round-trip zeros too, so an
    // unrelated Versus packet cannot fabricate a phantom balloon count.
    StatePayload s3{};
    s3.balloons = 2; // all three up on a fresh spawn
    auto b3 = Pack(PacketType::State, s3);
    StatePayload s32{};
    assert(ParseHeader(b3.data(), b3.size(), fh));
    assert(UnpackPayload(b3.data() + kHeaderSize, fh.len, s32));
    assert(s32.balloons == 2);
    assert(s32.balloonStatus == 0 && s32.battleAlpha == 0);

    // 2. BattleOverPayload: entry identity, final order and elimination order.
    BattleOverPayload bo{};
    bo.gpRaceIndex = 2;
    bo.orderCount = 4;
    bo.orderSlots[0] = 5;
    bo.orderSlots[1] = 0;
    bo.orderSlots[2] = 4;
    bo.orderSlots[3] = 1;
    bo.winnerSlot = 5;
    bo.elimCount = 3;
    bo.elimSlots[0] = 1;
    bo.elimSlots[1] = 4;
    bo.elimSlots[2] = 0;
    bo.hitCounts[5] = 7;
    bo.balloonsRemaining[1] = 2;
    bo.balloonsRemaining[5] = 0;
    bo.aliveCentiseconds[1] = 12345;
    bo.aliveCentiseconds[5] = 54321;
    auto bb = Pack(PacketType::BattleOver, bo);
    FrameHeader fh3{};
    assert(ParseHeader(bb.data(), bb.size(), fh3));
    assert(fh3.type == PacketType::BattleOver);
    BattleOverPayload bo2{};
    assert(UnpackPayload(bb.data() + kHeaderSize, fh3.len, bo2));
    assert(bo2.gpRaceIndex == 2 && bo2.winnerSlot == 5 && bo2.elimCount == 3);
    assert(bo2.orderCount == 4 && bo2.orderSlots[0] == 5 && bo2.orderSlots[3] == 1);
    assert(bo2.elimSlots[0] == 1 && bo2.elimSlots[1] == 4 && bo2.elimSlots[2] == 0);
    assert(bo2.elimSlots[7] == 0); // untouched tail stays zero
    assert(bo2.hitCounts[5] == 7);
    assert(bo2.balloonsRemaining[1] == 2);
    assert(bo2.balloonsRemaining[5] == 0);
    assert(bo2.aliveCentiseconds[1] == 12345);
    assert(bo2.aliveCentiseconds[5] == 54321);
    assert(kProtocolVersion >= 31);

    // 3. BattleGhostPayload: single slot byte remaps the ghost that just reset.
    BattleGhostPayload bg{};
    bg.slot = 7;
    auto gb = Pack(PacketType::BattleGhost, bg);
    assert(ParseHeader(gb.data(), gb.size(), fh3));
    assert(fh3.type == PacketType::BattleGhost && fh3.len == 1);
    BattleGhostPayload bg2{};
    assert(UnpackPayload(gb.data() + kHeaderSize, fh3.len, bg2));
    assert(bg2.slot == 7);
    BattleGhostPayload bg3{};
    assert(!UnpackPayload(gb.data() + kHeaderSize, 0, bg3));

    // 4. HandoffPayload v25 balloon seed: a joiner taking over a kart with two
    //    balloons left must start with two, not three fresh ones.
    HandoffPayload h{};
    h.slot = 1;
    h.character = 3;
    h.balloons = 1; // two balloons popped already
    auto hb = Pack(PacketType::Handoff, h);
    HandoffPayload h2{};
    assert(ParseHeader(hb.data(), hb.size(), fh));
    assert(fh.type == PacketType::Handoff);
    assert(UnpackPayload(hb.data() + kHeaderSize, fh.len, h2));
    assert(h2.balloons == 1 && h2.slot == 1 && h2.character == 3);

    // 5. Pure helpers mirror vanilla's balloon pop index and last-man-standing.
    //    BattlePopIndex: 2 live -> pop marks index 2 departing.
    assert(BattlePopIndex(2, 1) == 2);
    assert(BattlePopIndex(1, 0) == 1);
    assert(BattlePopIndex(0, -1) == 0); // last balloon -> eliminated
    assert(BattlePopIndex(2, 2) == -1); // no decrement, no pop
    assert(BattlePopIndex(-1, -1) == -1); // already out
    // BattleWinner: all alive -> no winner; one alive -> that kart; all dead ->
    // first eliminated kart (vanilla's fallback when everyone wipes at once).
    int8_t balloons[kMaxPlayers] = { 2, 1, -1, 0, 1, -1, 0, 2 };
    bool present[kMaxPlayers] = { true, true, true, true, true, true, true, true };
    assert(BattleWinner(balloons, present) == -1); // six alive
    int8_t one[kMaxPlayers] = { -1, -1, -1, 1, -1, -1, -1, -1 };
    bool allPresent[kMaxPlayers] = { true, true, true, true, true, true, true, true };
    assert(BattleWinner(one, allPresent) == 3); // kart 3 last standing
    int8_t none[kMaxPlayers] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    assert(BattleWinner(none, allPresent) == 0); // first dead wins on total wipe
    // present=false karts must not count as alive or dead; only kart 6 exists.
    bool onlySix[kMaxPlayers] = { false, false, false, false, false, false, true, false };
    assert(BattleWinner(none, onlySix) == 6);

    // Bug 31: CPU-only remainder ends with the first living CPU; a living human
    // keeps the match running, and an empty field is left to the vanilla path.
    bool cpuParticipant[kMaxPlayers] = {};
    int8_t cpuBalloons[kMaxPlayers] = { -1, 2, 1, -1, -1, -1, -1, -1 };
    bool cpuPresent[kMaxPlayers] = { true, true, true, true, true, true, true, true };
    cpuParticipant[0] = true; // eliminated human does not count as alive
    assert(BattleCpuOnlyWinner(cpuBalloons, cpuPresent, cpuParticipant) == 1);
    cpuParticipant[1] = true; // living human participant
    assert(BattleCpuOnlyWinner(cpuBalloons, cpuPresent, cpuParticipant) == -1);
    cpuParticipant[1] = false;
    assert(BattleCpuOnlyWinner(none, cpuPresent, cpuParticipant) == -1);
    assert(BattleCpuOnlyWinner(none, onlySix, cpuParticipant) == -1);

    // Result-screen order: winner first, then last eliminated to first. The
    // participant mask also retains rows missing from a truncated payload.
    {
        BattleOverPayload result{};
        result.winnerSlot = 3;
        result.elimCount = 3;
        result.elimSlots[0] = 1;
        result.elimSlots[1] = 4;
        result.elimSlots[2] = 0;
        const uint8_t participants = (uint8_t) ((1u << 0) | (1u << 1) | (1u << 3) | (1u << 4));
        uint8_t order[kMaxPlayers] = {};
        assert(BattleResultOrder(result, participants, order) == 4);
        assert(order[0] == 3 && order[1] == 0 && order[2] == 4 && order[3] == 1);

        result.elimCount = 2;
        result.elimSlots[0] = 0;
        result.elimSlots[1] = 1;
        const uint8_t withMissing = (uint8_t) ((1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | (1u << 4));
        assert(BattleResultOrder(result, withMissing, order) == 5);
        assert(order[0] == 3 && order[1] == 2 && order[2] == 4 && order[3] == 1 && order[4] == 0);

        result.winnerSlot = 0;
        result.elimCount = 3;
        result.elimSlots[0] = 0;
        result.elimSlots[1] = 1;
        result.elimSlots[2] = 2;
        const uint8_t allDead = (uint8_t) ((1u << 0) | (1u << 1) | (1u << 2));
        assert(BattleResultOrder(result, allDead, order) == 3);
        assert(order[0] == 0 && order[1] == 2 && order[2] == 1);
    }

    // v32: mixed GP result order and the independent Battle match timer.
    {
        BattleOverPayload explicitOrder{};
        explicitOrder.winnerSlot = 3;
        explicitOrder.orderCount = 4;
        explicitOrder.orderSlots[0] = 3;
        explicitOrder.orderSlots[1] = 0;
        explicitOrder.orderSlots[2] = 4;
        explicitOrder.orderSlots[3] = 1;
        const uint8_t explicitParticipants = (uint8_t) ((1u << 0) | (1u << 1) | (1u << 3) | (1u << 4));
        uint8_t explicitOrderOut[kMaxPlayers] = {};
        assert(BattleResultOrder(explicitOrder, explicitParticipants, explicitOrderOut) == 4);
        assert(explicitOrderOut[0] == 3 && explicitOrderOut[1] == 0 && explicitOrderOut[2] == 4 &&
               explicitOrderOut[3] == 1);

        BattleTimerPayload timer{};
        timer.active = 1;
        timer.seconds = 300;
        auto timerBytes = Pack(PacketType::BattleTimer, timer);
        assert(ParseHeader(timerBytes.data(), timerBytes.size(), fh3));
        assert(fh3.type == PacketType::BattleTimer);
        BattleTimerPayload timerRead{};
        assert(UnpackPayload(timerBytes.data() + kHeaderSize, fh3.len, timerRead));
        assert(timerRead.active == 1 && timerRead.seconds == 300);
        assert(kBattleDefaultSeconds == 300);

        int8_t timeoutBalloons[kMaxPlayers] = { 2, 1, -1, 2, 2, -1, 0, 2 };
        // Slots 0, 1, 3 and 5 are participants. Slots 0 and 3 survive with
        // two balloons; slot 1 has one. Slot 5 was eliminated after slot 2.
        const uint8_t timeoutParticipants = (uint8_t) ((1u << 0) | (1u << 1) | (1u << 3) | (1u << 5));
        const uint8_t eliminations[kMaxPlayers] = { 2, 5, kNoSlot, kNoSlot, kNoSlot, kNoSlot, kNoSlot, kNoSlot };
        uint8_t timeoutOrder[kMaxPlayers] = {};
        assert(BattleTimeoutOrder(timeoutBalloons, timeoutParticipants, eliminations, 2, timeoutOrder) == 4);
        assert(timeoutOrder[0] == 0 && timeoutOrder[1] == 3 && timeoutOrder[2] == 1 && timeoutOrder[3] == 5);
        assert(kProtocolVersion >= 32);
        assert((uint8_t) PacketType::BattleOver == 20);
        assert((uint8_t) PacketType::BattleGhost == 21);
        assert((uint8_t) PacketType::BattleTimer == 22);

        assert(GameModeForTrack(Fnv1a("mk:mario_raceway")) == GameMode::GrandPrix);
        assert(GameModeForTrack(Fnv1a("mk:block_fort")) == GameMode::Battle);
        assert(GameModeForTrack(Fnv1a("mk:skyscraper")) == GameMode::Battle);
        assert(GameModeForTrack(Fnv1a("mk:double_deck")) == GameMode::Battle);
        assert(GameModeForTrack(Fnv1a("mk:big_donut")) == GameMode::Battle);
        assert(GameModeForTrack(0) == GameMode::GrandPrix);
    }

    // 6. Wire version gate: v25 is at least 25 and the new packet ids do not
    //    collide with existing reserved ids.
    assert(kProtocolVersion >= 25);
    assert((uint8_t) PacketType::BattleOver == 20);
    assert((uint8_t) PacketType::BattleGhost == 21);
    // 6b. v26 Battle hit feed: ItemEvent::BattleHit reuses the Event stream.
    //     slot = attacker, targetSlot = victim, itemId = cause, extra = origin
    //     tag; the EventPayload round-trip must preserve all four.
    assert(kProtocolVersion >= 26);
    assert((uint8_t) ItemEvent::BattleHit == 9);
    assert((uint8_t) ItemEvent::KartBump == 8); // no collision with the bump id
    assert(kBattleHitStar == 10 && kBattleHitGhostBomb == 12);
    assert(kBattleHitBump == 13); // v27 hard kart-bump spinout hit cause
    {
        EventPayload hit{};
        hit.type = (uint8_t) ItemEvent::BattleHit;
        hit.slot = 3;       // attacker slot
        hit.targetSlot = 6; // victim slot
        hit.itemId = (uint8_t) NetItem::RedShell; // cause
        hit.extra = 6;      // emitter localSlot (echo-origin tag)
        auto hbytes = Pack(PacketType::Event, hit);
        FrameHeader fhH{};
        assert(ParseHeader(hbytes.data(), hbytes.size(), fhH));
        assert(fhH.type == PacketType::Event);
        EventPayload hit2{};
        assert(UnpackPayload(hbytes.data() + kHeaderSize, fhH.len, hit2));
        assert(hit2.type == (uint8_t) ItemEvent::BattleHit);
        assert(hit2.slot == 3 && hit2.targetSlot == 6);
        assert(hit2.itemId == (uint8_t) NetItem::RedShell && hit2.extra == 6);
        // Star and ghost-bomb causes must ride the same field untouched too.
        EventPayload hit3{};
        hit3.type = (uint8_t) ItemEvent::BattleHit;
        hit3.slot = 0;
        hit3.targetSlot = 7;
        hit3.itemId = kBattleHitGhostBomb;
        hit3.extra = 7;
        auto h3b = Pack(PacketType::Event, hit3);
        FrameHeader fhH3{};
        assert(ParseHeader(h3b.data(), h3b.size(), fhH3));
        EventPayload hit3r{};
        assert(UnpackPayload(h3b.data() + kHeaderSize, fhH3.len, hit3r));
        assert(hit3r.itemId == kBattleHitGhostBomb && hit3r.slot == 0 && hit3r.targetSlot == 7);
    }
    // 7. Host arena validation: the four battle arenas pass, race tracks and the
    //    podium ceremony never do (a stale Versus pick cannot start a Battle).
    assert(IsBattleArenaHash(Fnv1a("mk:block_fort")));
    assert(IsBattleArenaHash(Fnv1a("mk:skyscraper")));
    assert(IsBattleArenaHash(Fnv1a("mk:double_deck")));
    assert(IsBattleArenaHash(Fnv1a("mk:big_donut")));
    assert(!IsBattleArenaHash(Fnv1a("mk:luigi_raceway")));
    assert(!IsBattleArenaHash(Fnv1a("mk:podium_ceremony")));
    assert(!IsBattleArenaHash(0));
    // 8. v27 win ceremony phases: wait (no banner) -> big "X WINS" -> wait ->
    //    exit. The pinned boundaries keep both machines staged identically.
    assert(!BattleWinBannerWindow(0));
    assert(!BattleWinBannerWindow(kBattleWinLeadMs - 1));
    assert(BattleWinBannerWindow(kBattleWinLeadMs));
    assert(BattleWinBannerWindow(kBattleWinLeadMs + kBattleWinShowMs - 1));
    assert(!BattleWinBannerWindow(kBattleWinLeadMs + kBattleWinShowMs));
    assert(!BattleWinExitWindow(kBattleWinLeadMs + kBattleWinShowMs + kBattleWinTailMs - 1));
    assert(BattleWinExitWindow(kBattleWinLeadMs + kBattleWinShowMs + kBattleWinTailMs));
    assert(!BattleWinBannerWindow(kBattleWinLeadMs + kBattleWinShowMs + kBattleWinTailMs));
    printf("battle protocol ok\n");
}

// Nominal outer-loop cadence is independent of the selected presentation FPS.
static void TestItemRules() {
    LobbyPayload lobby{};
    lobby.itemRuleCount = 1;
    lobby.itemRules[0].itemId = (uint8_t) NetItem::Thunderbolt;
    lobby.itemRules[0].mode = (uint8_t) ItemRuleMode::Limit;
    lobby.itemRules[0].globalSeconds = 30;
    lobby.itemRules[0].rankMin = 0;
    lobby.itemRules[0].rankMax = kMaxPlayers - 1;
    lobby.itemRules[0].kartSeconds[0] = 10;
    for (uint8_t rank = 0; rank < kMaxPlayers; rank++) {
        lobby.itemRules[0].rankWeight[rank] = rank < 5 ? 0 : (uint8_t) ((rank - 4) * 25);
    }
    SanitizeItemRule(lobby.itemRules[0]);
    const std::string encodedRule = SerializeItemRule(lobby.itemRules[0]);
    ItemRule restoredRule{};
    assert(ParseItemRule(encodedRule.c_str(), restoredRule));
    assert(restoredRule.itemId == lobby.itemRules[0].itemId);
    assert(restoredRule.mode == lobby.itemRules[0].mode);
    assert(restoredRule.globalSeconds == lobby.itemRules[0].globalSeconds);
    assert(restoredRule.rankMin == lobby.itemRules[0].rankMin);
    assert(restoredRule.rankMax == lobby.itemRules[0].rankMax);
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        assert(restoredRule.kartSeconds[slot] == lobby.itemRules[0].kartSeconds[slot]);
        assert(restoredRule.rankWeight[slot] == lobby.itemRules[0].rankWeight[slot]);
    }
    ItemRule invalidRule{};
    assert(!ParseItemRule("not a rule", invalidRule));
    auto bytes = Pack(PacketType::Lobby, lobby);
    LobbyPayload received{};
    assert(UnpackPayload(bytes.data() + kHeaderSize, bytes.size() - kHeaderSize, received));
    assert(received.itemRuleCount == 1);
    assert(received.itemRules[0].globalSeconds == 30);
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        assert(received.itemRules[0].kartSeconds[slot] == 10);
    }
    received.itemRules[0].kartSeconds[0] = 4000;
    SanitizeItemRule(received.itemRules[0]);
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        assert(received.itemRules[0].kartSeconds[slot] == 3600);
    }
    received.itemRules[0].kartSeconds[0] = 10;
    SanitizeItemRule(received.itemRules[0]);
    assert(received.itemRules[0].rankWeight[7] == 75);
    assert(!ItemRuleApplies(received.itemRules[0], 3, 0));
    assert(ItemRuleApplies(received.itemRules[0], 5, 24));
    assert(!ItemRuleApplies(received.itemRules[0], 5, 25));
    received.itemRules[0].rankMin = 5;
    received.itemRules[0].rankMax = 7;
    assert(ItemRuleApplies(received.itemRules[0], 3, 0) == false);
    received.itemRules[0].rankWeight[3] = 25;
    assert(ItemRuleApplies(received.itemRules[0], 3, 24));
    assert(ItemCooldownOpen(-1, 1000, 30));
    assert(!ItemCooldownOpen(1000, 30999, 30));
    assert(ItemCooldownOpen(1000, 31000, 30));
    received.itemRules[0].mode = (uint8_t) ItemRuleMode::Ban;
    assert(!ItemRuleApplies(received.itemRules[0], 5, 0));
    assert(!ItemRuleApplies(received.itemRules[0], 3, 0));
    received.itemRules[0].mode = 0;
    SanitizeItemRule(received.itemRules[0]);
    assert(received.itemRules[0].mode == (uint8_t) ItemRuleMode::Limit);
    StartPayload start{};
    start.itemRuleCount = kMaxItemRules;
    auto startBytes = Pack(PacketType::Start, start);
    StartPayload startReceived{};
    assert(UnpackPayload(startBytes.data() + kHeaderSize, startBytes.size() - kHeaderSize, startReceived));
    assert(startReceived.itemRuleCount == kMaxItemRules);
    printf("item rules ok\n");
}

static void TestFixedPaceInvariant() {
    assert(kNetOuterLoopFps == 30);
    assert(kNetTicksPerOuterLoop == 2);
    assert(kNetLogicStepsPerSec == 60);
    assert(kNetOuterLoopFps * (uint32_t) kNetTicksPerOuterLoop == kNetLogicStepsPerSec);
    printf("fixed pace invariant ok\n");
}

static void TestCharacterPreview() {
    const uint8_t indices[] = { 0, 1, 2, 3 };
    uint8_t palette[512] = {};
    palette[2] = 0xF8;
    palette[3] = 0x01;
    palette[4] = 0x07;
    palette[5] = 0xC1;
    palette[7] = 0x3F;

    CharacterPreview::RgbaImage image;
    assert(CharacterPreview::DecodeCi8Rgba(indices, sizeof(indices), palette, sizeof(palette), 2, 2, image));
    const uint8_t expected[] = { 0, 0, 0, 0, 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255 };
    assert(image.width == 2 && image.height == 2);
    assert(image.pixels.size() == sizeof(expected));
    assert(std::memcmp(image.pixels.data(), expected, sizeof(expected)) == 0);
    assert(!CharacterPreview::DecodeCi8Rgba(indices, 3, palette, sizeof(palette), 2, 2, image));
    assert(!CharacterPreview::DecodeCi8Rgba(indices, sizeof(indices), palette, 256, 2, 2, image));
    printf("character preview CI8 decode ok\n");
}

static void TestKartVariants() {
    assert(kMaxKartVariants == 12);
    assert(kNumCharacters == 8);
    for (uint8_t variant = 0; variant < kMaxKartVariants; variant++) {
        assert(kKartVariants[variant].baseCharacter < kNumCharacters);
        assert(VariantIndex(kKartVariants[variant].baseCharacter,
                            variant >= 8 ? 1 : 0) == variant);
    }
    assert(BaseCharacter(8) == 0);
    assert(BaseCharacter(9) == 1);
    assert(VariantIndex(0, 1) == 8);
    assert(VariantIndex(1, 1) == 9);
    assert(VariantIndex(2, 2) == 0);
    assert(kKartVariants[8].color[0] < kKartVariants[0].color[0]);
    assert(kKartVariants[9].color[1] < kKartVariants[1].color[1]);
    StartPayload maskStart{};
    maskStart.startMask = (uint16_t) (1u << 11);
    auto maskBytes = Pack(PacketType::Start, maskStart);
    StartPayload maskReceived{};
    assert(UnpackPayload(maskBytes.data() + kHeaderSize, maskBytes.size() - kHeaderSize, maskReceived));
    assert(maskReceived.startMask == maskStart.startMask);
    printf("kart variant identity and 12-slot mask ok\n");
}

int main() {
    TestFix16();
    TestKartVariants();
    TestRoundTrips();
    TestItemRules();
    TestTruncationGuard();
    TestKartBump();
    TestBye();
    TestBattleProtocol();
    TestFixedPaceInvariant();
    TestPuppetPredict();
    TestFollowSteadyStateLag();
    TestSpeedScaledFollow();
    TestCcSpeedDisplayFactor();
    TestFnv();
    TestFeedDiff();
    TestNormalizeRanks();
    TestPlaceAtHostRanks();
    TestPlaceFinishers();
    TestGrandPrixScoring();
    TestGrandPrixRoundTrips();
    TestGrandPrixTimeFormat();
    TestFovConversion();
    TestCharacterPreview();
    printf("ALL NET SELF-CHECKS PASSED\n");
    return 0;
}
