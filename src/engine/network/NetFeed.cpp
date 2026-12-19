#include "NetFeed.h"

#include <chrono>

namespace SK::Net {

namespace {
uint64_t SteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

const char* CharacterWord(uint8_t character) {
    return character < kNumCharacters ? kCharacterNames[character] : "?";
}

const char* NameOr(const FeedSlot& s) {
    return s.name[0] != '\0' ? s.name : "Player";
}
} // namespace

NetFeed& NetFeed::Instance() {
    static NetFeed instance;
    return instance;
}

void NetFeed::Observe(const FeedSlot (&slots)[kMaxPlayers]) {
    if (mHasShadow) {
        for (uint8_t i = 0; i < kMaxPlayers; i++) {
            const FeedSlot& was = mShadow[i];
            const FeedSlot& now = slots[i];
            if (!was.used && now.used) {
                Push(std::string(NameOr(now)) + " has entered the game and is " + CharacterWord(now.character));
            } else if (was.used && !now.used) {
                Push(std::string(NameOr(was)) + " has left the game");
            } else if (was.used && now.used && was.character != now.character) {
                Push(std::string(NameOr(now)) + " is now " + CharacterWord(now.character));
            }
        }
    }
    for (uint8_t i = 0; i < kMaxPlayers; i++) {
        mShadow[i] = slots[i];
    }
    mHasShadow = true;
}

void NetFeed::ResetShadow() {
    memset(mShadow, 0, sizeof(mShadow));
    mHasShadow = false;
    mLines.clear();
}

void NetFeed::Prune() {
    const uint64_t now = SteadyMs();
    while (!mLines.empty() && now - mLines.front().bornMs > kLineLifetimeMs) {
        mLines.pop_front();
    }
}

void NetFeed::Announce(const std::string& text) {
    if (text.empty()) {
        return;
    }
    Push(text);
}

void NetFeed::Push(const std::string& text) {
    // A flapping peer must not flood the banner stack; oldest lines go first.
    if (mLines.size() >= kMaxLines) {
        mLines.pop_front();
    }
    mLines.push_back({ text, SteadyMs() });
}

} // namespace SK::Net
