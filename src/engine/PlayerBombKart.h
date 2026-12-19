#pragma once

#include <libultraship.h>
#include "CoreMath.h"

class PlayerBombKart {
public:

    enum PlayerBombKartState {
        DISABLED,
        ACTIVE,
    };

    PlayerBombKart();

    ~PlayerBombKart() {
        _count--;
    }

    static size_t GetCount() {
        return _count;
    }

    s16 state = PlayerBombKartState::DISABLED;
    FVector pos = {0, 0, 0};
    f32 surfaceHeight = 0;
    s32 _primAlpha = 0;
    // v25 net Battle: the kart this bomb belongs to. LoadMtx used to grab
    // gPlayerOne[cameraId] for the orientation, which is only the same kart as
    // playerId when each split-screen has its own camera (offline). In a net
    // battle one camera draws the whole 8-row field (cameraId 0), so every
    // ghost bomb would inherit kart 0's orientation; loading by the bomb's own
    // playerId fixes that while staying byte-identical offline.
    size_t _playerId = 0;

    void Draw(size_t playerId, s32 cameraId);
    void func_800563DC(s32 cameraId, s32 arg2);
    void func_800562E4(s32 cameraId, s32 arg0, s32 arg1, s32 arg2, s32 id);
    void func_8005669C(s32 cameraId, s32 arg2);
    void LoadMtx(s32 cameraId);
private:
    static u32 vec[3][3];
    static size_t _count;
    size_t _idx;
};
