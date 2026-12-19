#pragma once

// Join/leave announcements for the race overlay. The roster replicated by
// NetSession is the only input: every machine (and the host, from the payload
// it is about to broadcast) diffs consecutive snapshots and phrases the
// transitions as sentences. No extra protocol traffic - joins, takeovers and
// character changes already trigger a SendLobbySnapshot() broadcast.

#include <cstdint>
#include <deque>
#include <string>

#include "NetProtocol.h"

namespace SK::Net {

// Flat view of one roster row, so the diff does not depend on NetSession.h.
struct FeedSlot {
    bool used = false;
    uint8_t character = 0;
    char name[kMaxNameLen] = "";
};

struct FeedLine {
    std::string text;
    uint64_t bornMs = 0;
};

class NetFeed {
public:
    static NetFeed& Instance();

    // Push one announcement line into the same banner stack Observe uses (same
    // top-centre rendering, 8 s lifetime). Bugfix round 4: events that land in
    // the same frame are both kept and appended BELOW the still-active older
    // line (cap raised to 8 so a rapid Battle burst never evicts a live line).
    void Announce(const std::string& text);
    // Diff the incoming roster against the last observed one and queue a line
    // per transition. First call after ResetShadow() only stores, never talks.
    void Observe(const FeedSlot (&slots)[kMaxPlayers]);
    // Forget the shadow roster: the next Observe() seeds it silently. Call on
    // host/join/leave so a fresh session cannot replay stale diffs.
    void ResetShadow();
    // Drop lines older than their lifetime; call once per frame.
    void Prune();

    // Lines still on screen, oldest first (banner stack order).
    const std::deque<FeedLine>& Lines() const { return mLines; }
    static uint64_t LineLifetimeMs() {
        return kLineLifetimeMs;
    }

private:
    NetFeed() = default;

    void Push(const std::string& text);

    FeedSlot mShadow[kMaxPlayers];
    bool mHasShadow = false;
    std::deque<FeedLine> mLines;

    static constexpr uint64_t kLineLifetimeMs = 8000;
    // Bugfix round 4: was 4 - a rapid Battle burst (simultaneous bumps/hits)
    // evicted a still-active line. 8 keeps every live event; expiry is still
    // the lifetime so the screen never piles up beyond ~one row per hit.
    static constexpr size_t kMaxLines = 8;
};

} // namespace SK::Net
