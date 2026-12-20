#include <libultraship.h>
#include <stdio.h>
#include <macros.h>
#include <mk64.h>
#include <common_structs.h>
#include <defines.h>
#include <sounds.h>
#include "engine/TrackBrowser.h"
#include "camera.h"
#include "waypoints.h"
#include "replays.h"
#include "main.h"
#include "code_800029B0.h"
#include "code_80057C60.h"
#include "update_objects.h"
#include "menu_items.h"
#include "code_80005FD0.h"
#include "spawn_players.h"
#include "audio/external.h"
#include "race_logic.h"
#include "skybox_and_splitscreen.h"
#include "math_util_2.h"
#include "effects.h"
#include "math.h"
#include "menus.h"
#include "sounds.h"
#include "port/Game.h"
#include "port/audio/HMAS.h"
#include "engine/editor/Editor.h"

extern s16 gPlayerBalloonCount[];
extern s16 D_8016348C;

extern s32 gLapCountByPlayerId[];
extern u16 D_802BA048;

extern s32 D_8018D2AC;
extern s32 D_802B91E0;

// v27 Battle bump partner: the OTHER kart of the last kart-vs-kart contact this
// tick, per playerId (-1 = none). Cleared at the top of func_802909F0, set in
// func_802903D8's bump branch, read by func_8002B9CC when the hard-speed
// spinout fires (the balloon-pop path) so the hit feed can log "X hit Y with a
// bump".
s32 gBattleBumpPartnerPid[NUM_PLAYERS];

u16 D_802BA030;
u16 D_802BA032;

float D_802BA034;

s32 D_802BA038;
UNUSED s32 D_802BA03C;

s16 D_802BA040[4];
u16 D_802BA048;

void func_8028DF00(void) {
    struct Controller* controllers = &gControllers[0];
    s32 i;
    for (i = 0; i < 4; i++) {
        D_802BA040[i] = controllers->button;
        controllers++;
    }
}

void func_8028DF38(void) {
    struct Controller* controllers = &gControllers[0];
    s32 i;
    for (i = 0; i < 4; i++) {
        controllers->buttonPressed = (controllers->button & (D_802BA040[i] ^ controllers->button));
        controllers->buttonDepressed = (D_802BA040[i] & (D_802BA040[i] ^ controllers->button));
        controllers->button = D_802BA040[i];
        controllers++;
    }
}

void func_8028E028(void) {

    switch (gPlayerCountSelection1) {
        case 2:
            *(gNmiUnknown4 + gPlayerWinningIndex) += 1;
            break;
        case 3:
            *(gNmiUnknown5 + gPlayerWinningIndex) += 1;
            break;
        case 4:
            *(gNmiUnknown6 + gPlayerWinningIndex) += 1;
            break;
    }
    func_800CA118((u8) gPlayerWinningIndex);
    gRaceState = RACE_FINISHED;
    D_802BA038 = 10;
}

void update_player_battle_status(void) {
    Player* player;
    s32 playerIndex;
    s16 playersAlive[8];
    s16 playersDead[8];
    s16 aliveCounter = 0;
    s16 deadCounter = 0;
    // v25 net Battle: the netplay field is an 8-row grid (gPlayerCountSelection1
    // is pinned to 1 there), so the stock 4-kart scan would never see rows 4..7.
    const s32 scanCount = (gModeSelection == BATTLE && NetplaySessionActive()) ? NUM_PLAYERS : 4;

    for (playerIndex = 0; playerIndex < scanCount; playerIndex++) {
        player = &gPlayers[playerIndex];
        if (!(player->type & PLAYER_EXISTS)) {
            continue;
        }
        if (player->type & PLAYER_CINEMATIC_MODE) {
            continue;
        }
        // If player has no balloons left
        if (gPlayerBalloonCount[playerIndex] < 0) {
            player->type |= PLAYER_CINEMATIC_MODE;
            playersDead[deadCounter] = (s16) (player - gPlayerOne);
            deadCounter++;
            func_800CA118((u8) playerIndex); // play sad character sound?
        } else {
            playersAlive[aliveCounter] = (s16) (player - gPlayerOne);
            aliveCounter++;
        }
    }
    // v25 net Battle: only the host (or offline) declares the match over. A
    // client still marks karts eliminated above from its mirrored balloon
    // counts for the visuals, but the win state is the host's to set - it
    // broadcasts BattleOver and both machines leave the scene via the seam.
    const bool mayDeclareWinner = !NetplaySessionActive() || NetIsHostRole();
    if (aliveCounter == 1) {
        if (mayDeclareWinner) {
            gPlayerWinningIndex = (s32) playersAlive[0];
            func_8028E028();
        }
    } else if (aliveCounter == 0) {
        if (mayDeclareWinner) {
            gPlayerWinningIndex = (s32) playersDead[0];
            func_8028E028();
        }
    }
}

void func_8028E298(void) {
    f32 temp_v0;
    s32 i;
    u16 temp_a2;

    for (i = 0; i < NUM_PLAYERS; i++) {

        if ((gPlayers[i].type & PLAYER_CINEMATIC_MODE)) {
            continue;
        }
        temp_a2 = gPathIndexByPlayerId[i];

        temp_v0 = ((2 - gPlayers[i].lapCount) * gPathCountByPathIndex[temp_a2]);
        temp_v0 += gPathCountByPathIndex[temp_a2] * (1.0f - gLapCompletionPercentByPlayerId[i]);
        temp_v0 /= 15.0f;

        gTimePlayerLastTouchedFinishLine[i] = gCourseTimer + temp_v0;
    }
    D_8016348C = 1;
    update_player_rankings();
}

void set_next_course(void) {

    if (D_80150120) {
        if (GetCupCursorPosition() == GetCupSize() - 1) { // CUP_COURSE_FOUR) {
            gGotoMode = ENDING;
        } else {
            D_800DC544++;
            SetCupCursorPosition(GetCupCursorPosition() + 1);
            gCourseIndexInCup++;
            gGotoMode = RACING;
        }
    } else {
        D_800DC544++;
        gCourseIndexInCup++;
        SetCupCursorPosition(GetCupCursorPosition() + 1);
        gGotoMode = RACING;
    }
}

void func_8028E438(void) {
    ScreenContext* temp_v0 = &gScreenContexts[gPlayerWinningIndex];
    s32 phi_v1_4;

    D_800DC5B0 = 1;

    switch (D_8015F894) {
        case 0:
            D_800DC5B8 = 0;
            D_8015F894 = 1;
            if (gPlayerCountSelection1 == 3) {
                func_800925CC();
            }
            break;
        case 1:
            if (temp_v0->screenWidth < SCREEN_WIDTH) {
                temp_v0->screenWidth += 2;
            }
            if (temp_v0->screenHeight < SCREEN_HEIGHT) {
                temp_v0->screenHeight += 2;
            }
            if (temp_v0->screenStartX < 160) {
                temp_v0->screenStartX += 1;

            } else if (temp_v0->screenStartX > 160) {
                temp_v0->screenStartX -= 1;
            }
            if (temp_v0->screenStartY < 120) {
                temp_v0->screenStartY += 1;
            } else if (temp_v0->screenStartY > 120) {
                temp_v0->screenStartY -= 1;
            }
            phi_v1_4 = 0;

            if (temp_v0->screenHeight >= SCREEN_HEIGHT) {
                phi_v1_4++;
                temp_v0->screenHeight = SCREEN_HEIGHT;
            }
            if (temp_v0->screenWidth >= SCREEN_WIDTH) {
                temp_v0->screenWidth = SCREEN_WIDTH;
                phi_v1_4++;
            }

            if (temp_v0->screenStartY == 120) {
                phi_v1_4++;
            }
            if (temp_v0->screenStartX == 160) {
                phi_v1_4++;
            }
            gScreenAspect = (f32) ((f32) temp_v0->screenWidth / (f32) temp_v0->screenHeight);
            if (phi_v1_4 == 4) {
                D_8015F894 = 2;
                gActiveScreenMode = SCREEN_MODE_1P;
                gScreenOneCtx->screenWidth = temp_v0->screenWidth;
                gScreenOneCtx->screenHeight = temp_v0->screenHeight;
                gScreenOneCtx->screenStartX = temp_v0->screenStartX;
                gScreenOneCtx->screenStartY = temp_v0->screenStartY;
                if (gModeSelection == BATTLE) {
                    // Bugfix round 5: net Battle runs its own timed win ceremony
                    // (wait -> big "X WINS" -> wait -> menu). Skip the vanilla
                    // BATTLE RANKING item so it never paints over it; offline
                    // Battle keeps the stock ranking menu.
                    if (!NetplaySessionActive()) {
                        func_80092604();
                    }
                } else if (gModeSelection == VERSUS) {
                    func_80092604();
                    func_80019DF4();
                } else {
                    func_80092564();
                    gRaceState = RACE_EXIT;
                }
            }
            break;
        case 2:
            break;
    }
}

void func_8028E678(void) {
    s32 phi_a0_10 = 0;

    D_800DC5B0 = 1;

    switch (D_8015F894) {
        case 0:
            // Unused switch?
            switch (gModeSelection) {
                case GRAND_PRIX:
                case VERSUS:
                    break;
                case TIME_TRIALS:
                    break;
            }
            D_800DC5B8 = 0;
            switch (gScreenModeSelection) {
                case SCREEN_MODE_1P:
                    D_8015F894 = 1;
                    break;
                case SCREEN_MODE_2P_SPLITSCREEN_HORIZONTAL:
                    D_8015F894 = 5;
                    break;
                case SCREEN_MODE_2P_SPLITSCREEN_VERTICAL:
                    D_8015F894 = 6;
                    break;
            }
            break;
        case 5:
            gScreenOneCtx->screenWidth -= 4;

            gScreenTwoCtx->screenWidth -= 4;

            gScreenOneCtx->screenStartX -= 2;

            gScreenTwoCtx->screenStartX += 2;

            if (gScreenOneCtx->screenWidth < 160) {
                gScreenOneCtx->screenWidth = 160;
                phi_a0_10++;
            }

            if (gScreenTwoCtx->screenWidth < 160) {
                gScreenTwoCtx->screenWidth = 160;
                phi_a0_10++;
            }

            if (gScreenOneCtx->screenStartX < 80) {
                gScreenOneCtx->screenStartX = 80;
                phi_a0_10++;
            }

            if (gScreenTwoCtx->screenStartX > SCREEN_HEIGHT) {
                gScreenTwoCtx->screenStartX = SCREEN_HEIGHT;
                phi_a0_10++;
            }

            gScreenAspect = (f32) ((f32) gScreenOneCtx->screenWidth / (f32) gScreenOneCtx->screenHeight);
            if (phi_a0_10 == 4) {
                D_8015F894 = 3;
                func_80092500();
                func_80019DE4();
                func_80041D24();
            }
            break;
        case 6:
            gScreenOneCtx->screenHeight -= 4;
            gScreenTwoCtx->screenHeight -= 4;
            gScreenOneCtx->screenStartY -= 2;
            gScreenTwoCtx->screenStartY += 2;

            if (gScreenOneCtx->screenHeight < 120) {
                gScreenOneCtx->screenHeight = 120;
                phi_a0_10++;
            }

            if (gScreenTwoCtx->screenHeight < 120) {
                gScreenTwoCtx->screenHeight = 120;
                phi_a0_10++;
            }

            if (gScreenOneCtx->screenStartY < 60) {
                gScreenOneCtx->screenStartY = 60;
                phi_a0_10++;
            }

            if (gScreenTwoCtx->screenStartY > 180) {
                gScreenTwoCtx->screenStartY = 180;
                phi_a0_10++;
            }

            gScreenAspect = (f32) ((f32) gScreenOneCtx->screenWidth / (f32) gScreenOneCtx->screenHeight);
            if (phi_a0_10 == 4) {
                D_8015F894 = 3;
                func_80092500();
                func_80019DE4();
            }
            break;
        case 1:
            gScreenOneCtx->screenHeight -= 2;
            gScreenOneCtx->screenWidth = (gScreenOneCtx->screenHeight * SCREEN_WIDTH) / SCREEN_HEIGHT;

            if (gScreenOneCtx->screenHeight < 120) {

                gScreenOneCtx->screenHeight = 120;
                gScreenOneCtx->screenWidth = (gScreenOneCtx->screenHeight * SCREEN_WIDTH) / SCREEN_HEIGHT;
                D_8015F894 = 2;

                gScreenTwoCtx->screenWidth = gScreenOneCtx->screenWidth;
                gScreenTwoCtx->screenHeight = gScreenOneCtx->screenHeight;
                gScreenTwoCtx->screenStartX = gScreenOneCtx->screenStartX;
                gScreenTwoCtx->screenStartY = gScreenOneCtx->screenStartY;

                gActiveScreenMode = SCREEN_MODE_2P_SPLITSCREEN_VERTICAL;
                gScreenAspect = 1.33333337;
                gPlayerCountSelection1 = 2;
                func_8003DB5C();
                func_8005994C();
            }
            break;
        case 2:
            gScreenOneCtx->screenStartX -= 4;

            gScreenOneCtx->screenStartY -= 2;

            if (gScreenOneCtx->screenStartX < 80) {
                gScreenOneCtx->screenStartX = 80;
                phi_a0_10++;
            }

            if (gScreenOneCtx->screenStartY < 60) {
                gScreenOneCtx->screenStartY = 60;
                phi_a0_10++;
            }
            gScreenTwoCtx->screenStartX += 4;
            gScreenTwoCtx->screenStartY += 2;

            if (gScreenTwoCtx->screenStartX > SCREEN_HEIGHT) {
                gScreenTwoCtx->screenStartX = SCREEN_HEIGHT;
                phi_a0_10++;
            }
            if (gScreenTwoCtx->screenStartY > 180) {
                gScreenTwoCtx->screenStartY = 180;
                phi_a0_10++;
            }
            if (phi_a0_10 == 4) {
                D_8015F894 = 7;
                D_802BA030 = 3;
            }
            break;
        case 7:
            D_802BA030--;
            if (D_802BA030 == 0) {
                D_8015F894 = 3;
                func_80092500();
                if (gModeSelection == GRAND_PRIX) {
                    func_80019DE4();
                } else {
                    func_80019E58();
                }
            }
            break;
        case 4:
            gIsInQuitToMenuTransition = 1;
            gQuitToMenuTransitionCounter = 5;
            gRaceState = RACE_EXIT;
            set_next_course();
            break;
    }
}

void func_8028EC38(s32 arg0) {
    gGotoMode = arg0;
    gRaceState = RACE_UNK;
    func_800CA330(25);
    func_800CA388(25);
    bDrawSkybox = true;
    D_800DC5B0 = 1;
    D_800DC5B8 = 0;
    D_802BA038 = 5;
    if(HMAS_IsPlaying(HMAS_MUSIC)) {
        HMAS_AddEffect(HMAS_MUSIC, HMAS_EFFECT_VOLUME, HMAS_LINEAR, 10, 0.0f);
    }
}

void func_8028EC98(void) {

    // We want music in multiplayer, so this was removed
    //if (gScreenModeSelection == SCREEN_MODE_3P_4P_SPLITSCREEN) {
    //    return;
    //}

    func_800029B0();

    enum MusicSeq sequence = CM_GetProps()->Sequence;

    if (sequence != MUSIC_SEQ_UNKNOWN) {
        play_sequence(sequence);
    }
}

void start_race(void) {
    s32 i;

    D_8015011E = -1;
    if (!gDemoMode) {
        func_8028EC98();
    }

    if (gRaceState == RACE_STAGING) {
        gRaceState = RACE_IN_PROGRESS;
    }

    for (i = 0; i < NUM_PLAYERS; i++) {

        if ((gPlayers[i].type & PLAYER_EXISTS) == 0) {
            continue;
        }

        // Sets player to human.
        if (gPlayers[i].type & PLAYER_START_SEQUENCE) {
            gPlayers[i].type ^= PLAYER_START_SEQUENCE;
        }
    }
}

f32 func_8028EE8C(s32 arg0) {
    f32 temp_v0 = gPlayers[arg0].pos[2];
    f32 temp_v1 = gPlayers[arg0].oldPos[2];
    f32 temp_f14 = D_8015F8D0[2] - temp_v0;
    f32 temp_f16 = temp_v1 - D_8015F8D0[2];
    return gCourseTimer - ((TRACK_TIMER_ITER_f * temp_f14) / (temp_f14 + temp_f16));
}

void func_8028EEF0(s32 i) {
    gPlayers[i].type |= PLAYER_CINEMATIC_MODE;
}

void func_8028EF28(void) {
    s16 currentPosition;
    s32 i;

    for (i = 0; i < NUM_PLAYERS; i++) {
        Player* player = &gPlayers[i];

        if ((gPlayers[i].type & PLAYER_EXISTS) == 0) {
            continue;
        }

        if (gLapCountByPlayerId[i] < gPlayers[i].lapCount) {
            gPlayers[i].lapCount--;
        } else if (gLapCountByPlayerId[i] > gPlayers[i].lapCount) {
            gPlayers[i].lapCount++;

            // Netplay client-server: a guest kart is PLAYER_HUMAN on the HOST only so
            // its networked pad drives its physics - there is no human at this machine
            // for it. Everything below is vanilla's "a human finished" cascade: it
            // retires the kart (PLAYER_CINEMATIC_MODE, which update_race_position_data
            // then skips, so the kart visibly stops) and, in a 2-player race, ends the
            // race and force-spins-out the runner-up. Reported from the first CS run
            // ("Luigi suddenly stopped", "Mario got hit and Luigi crashed the same
            // way"). Excluding these karts restores exactly what puppet mode does,
            // where they are CPU/stripped and fall through to the CPU lap-3 branch.
            // The OR is the mirror case: on a client-server CLIENT our OWN kart is a
            // puppet (stripped of PLAYER_HUMAN, so it cannot match the test above),
            // yet this cascade is precisely what ENDS the versus race on this machine.
            // It must still run when the local player's kart finishes, exactly as it
            // does for the same kart in classic netplay, where it is a real HUMAN.
            if (((gPlayers[i].type & PLAYER_HUMAN) != 0 && !NetHostGuestKart(i)) ||
                NetCsClientOwnKart(i)) {
                if (gPlayers[i].lapCount == 3) {
                    func_8028EEF0(i);

                    currentPosition = gPlayers[i].currentRank;
                    gPlayers[i].type |= PLAYER_CPU;

                    if (currentPosition < 4) {
                        D_80150120 = 1;
                    }

                    func_800CA118((u8) i);
                    if ((D_802BA032 & PLAYER_EXISTS) == 0) {
                        D_802BA032 |= PLAYER_EXISTS;
                    }

                    if (gModeSelection == GRAND_PRIX && gPlayerCountSelection1 == 2 && D_802BA048 == 0) {
                        D_802BA048 = 1;
                    }
                    if ((gPlayers[i].type & PLAYER_INVISIBLE_OR_BOMB) == 0) {
                        gRaceState = RACE_CALCULATE_RANKS;
                    }
                    if (gModeSelection == TIME_TRIALS) {
                        func_80005AE8(player);
                    }

                    if (gModeSelection == VERSUS) {
                        D_802BA038 = 180;
                        if (currentPosition == 0) {
                            gPlayerWinningIndex = i;
                        }
                        switch (gPlayerCountSelection1) {
                            case 2:
                                if (currentPosition == 0) {
                                    *(gNmiUnknown1 + i) += 1;
                                }
                                if (*(gNmiUnknown1 + i) > 99) {
                                    *(gNmiUnknown1 + i) = 99;
                                }
                                gRaceState = RACE_FINISHED;
                                i = gPlayerPositionLUT[1];
                                gPlayers[i].triggers |= SPINOUT_TRIGGER;
                                gPlayers[i].type |= PLAYER_CPU;
                                func_800CA118((u8) i);
                                break;
                            case 3:
                                if (currentPosition < 3) {
                                    *(gNmiUnknown2 + i * 3 + currentPosition) += 1;
                                }
                                if (*(gNmiUnknown2 + i * 3 + currentPosition) > 99) {
                                    *(gNmiUnknown2 + i * 3 + currentPosition) = 99;
                                }
                                if (currentPosition == 1) {
                                    gRaceState = RACE_FINISHED;
                                    i = gPlayerPositionLUT[2];
                                    *(gNmiUnknown2 + i * 3 + 2) += 1;
                                    if (*(gNmiUnknown2 + i * 3 + 2) > 99) {
                                        *(gNmiUnknown2 + i * 3 + 2) = 99;
                                    }
                                    gPlayers[i].triggers |= SPINOUT_TRIGGER;
                                    gPlayers[i].type |= PLAYER_CPU;
                                    func_800CA118((u8) i);
                                }
                                break;
                            case 4:
                                if (currentPosition < 3) {
                                    *(gNmiUnknown3 + i * 3 + currentPosition) += 1;
                                }
                                if (*(gNmiUnknown3 + i * 3 + currentPosition) > 99) {
                                    *(gNmiUnknown3 + i * 3 + currentPosition) = 99;
                                }
                                if (currentPosition == 2) {
                                    gRaceState = RACE_FINISHED;
                                    i = gPlayerPositionLUT[3];
                                    gPlayers[i].triggers |= SPINOUT_TRIGGER;
                                    gPlayers[i].type |= PLAYER_CPU;
                                    func_800CA118((u8) i);
                                }
                                break;
                        }
                    }

                } else if (gPlayers[i].lapCount == 2) {
                    if ((gPlayers[i].type & PLAYER_INVISIBLE_OR_BOMB) != 0) {
                        return;
                    }
                    if ((D_802BA032 & 0x4000) == 0) {
                        D_802BA032 |= 0x4000;
                        func_800CA49C((u8) i);
                    }
                }
            } else if (gPlayers[i].lapCount == 3) {
                func_8028EEF0(i);
                if (gModeSelection == TIME_TRIALS) {
                    func_80005AE8(player);
                }
            }
        }
    }
    if ((D_802BA048 != 0) && (D_802BA048 != 100)) {
        D_802BA048 = 100;
        set_places_end_course_with_time();
    }
}

void func_8028F3E8(void) {
}

// func_8028F3F0
void update_race_position_data(void) {
    s16 i;
    s16 position;

    for (i = 0; i < NUM_PLAYERS; i++) {
        if (((gPlayers[i].type & PLAYER_EXISTS) != 0) && ((gPlayers[i].type & PLAYER_CINEMATIC_MODE) == 0) &&
            ((gPlayers[i].type & PLAYER_INVISIBLE_OR_BOMB) == 0)) {
            position = gGPCurrentRaceRankByPlayerId[i];
            gPlayers[i].currentRank = position;
            gPlayerPositionLUT[position] = i;
        }
    }
}

void func_8028F474(void) {
    s32 i;

    switch (gRaceState) {
        case RACE_IN_PROGRESS:
        case RACE_CALCULATE_RANKS:
        case RACE_FINISHED:
        case RACE_EXIT:
            for (i = 0; i < NUM_PLAYERS; i++) {
                update_player(i);
            }
        case RACE_SETUP:
        case RACE_STAGING:
            update_vehicles();
            break;
    }
}

void func_8028F4E8(void) {
    if (gEnableDebugMode) {
        if (((gControllerFive->button & R_TRIG) != 0) && ((gControllerFive->button & L_TRIG) != 0) &&
            ((gControllerFive->button & A_BUTTON) != 0) && ((gControllerFive->button & B_BUTTON) != 0)) {

            func_800CA330(0x19);
            func_800CA388(0x19);
            gGotoMode = START_MENU_FROM_QUIT;
            gRaceState = RACE_UNK;
            bDrawSkybox = true;
            D_800DC5B0 = 1;
            D_800DC5B8 = 0;
            D_802BA038 = 5;
        }
    }
}

/**
 * On race launch, the screen starts small and quickly gets bigger
 * as an effect.
 */
void func_8028F588(void) {
    s16 screenWidth;

    if ((Editor_IsEnabled() == true) || (CM_IsTourEnabled() == true)) {
        gScreenOneCtx->screenWidth = SCREEN_WIDTH;
        gScreenOneCtx->screenHeight = SCREEN_HEIGHT;
        return;
    }

    switch (gActiveScreenMode) { /* irregular */
        case SCREEN_MODE_1P:
            screenWidth = (s16) (s32) (320.0f * D_802BA034);
            if (screenWidth < 0) {
                screenWidth = 1;
            }
            gScreenOneCtx->screenWidth = screenWidth;
            screenWidth = (s16) (s32) (240.0f * D_802BA034);
            if (screenWidth < 0) {
                screenWidth = 1;
            }
            gScreenOneCtx->screenHeight = screenWidth;
            break;
        case SCREEN_MODE_2P_SPLITSCREEN_VERTICAL:
            screenWidth = (s16) (s32) (160.0f * D_802BA034);
            if (screenWidth <= 0) {
                screenWidth = 1;
            } else if (screenWidth >= 0x140) {
                screenWidth = 0x013C;
            }
            gScreenOneCtx->screenWidth = screenWidth;
            gScreenTwoCtx->screenWidth = screenWidth;
            screenWidth = (s16) (s32) (240.0f * D_802BA034);
            if (screenWidth <= 0) {
                screenWidth = 1;
            } else if (screenWidth >= 0x1E0) {
                screenWidth = 0x01DC;
            }
            gScreenOneCtx->screenHeight = screenWidth;
            gScreenTwoCtx->screenHeight = screenWidth;
            break;
        case SCREEN_MODE_2P_SPLITSCREEN_HORIZONTAL:
            screenWidth = (s16) (s32) (320.0f * D_802BA034);
            if (screenWidth <= 0) {
                screenWidth = 1;
            } else if (screenWidth >= 0x280) {
                screenWidth = 0x027C;
            }
            gScreenOneCtx->screenWidth = screenWidth;
            gScreenTwoCtx->screenWidth = screenWidth;
            screenWidth = (s16) (s32) (120.0f * D_802BA034);
            if (screenWidth <= 0) {
                screenWidth = 1;
            } else if (screenWidth >= 0xF0) {
                screenWidth = 0x00EC;
            }
            gScreenOneCtx->screenHeight = screenWidth;
            gScreenTwoCtx->screenHeight = screenWidth;
            break;
        case SCREEN_MODE_3P_4P_SPLITSCREEN:
            screenWidth = (s16) (s32) (160.0f * D_802BA034);
            if (screenWidth <= 0) {
                screenWidth = 1;
            } else if (screenWidth >= 0x140) {
                screenWidth = 0x013C;
            }
            gScreenOneCtx->screenWidth = screenWidth;
            gScreenTwoCtx->screenWidth = screenWidth;
            gScreenThreeCtx->screenWidth = screenWidth;
            gScreenFourCtx->screenWidth = screenWidth;
            screenWidth = (s16) (s32) (120.0f * D_802BA034);
            if (screenWidth <= 0) {
                screenWidth = 1;
            } else if (screenWidth >= 0xF0) {
                screenWidth = 0x00EC;
            }
            gScreenOneCtx->screenHeight = screenWidth;
            gScreenTwoCtx->screenHeight = screenWidth;
            gScreenThreeCtx->screenHeight = screenWidth;
            gScreenFourCtx->screenHeight = screenWidth;
            break;
    }
}

void func_8028F8BC(void) {
    D_802BA034 = (f32) (D_802BA034 - 0.017f);
    if (D_802BA034 < 0.0f) {
        D_802BA034 = 0.0f;
    }
    func_8028F588();
}

void func_8028F914(void) {
    D_802BA034 = (f32) (D_802BA034 + 0.028f);
    if (D_802BA034 > 1.0f) {
        D_802BA034 = 1.0f;
    }
    func_8028F588();
}

void func_8028F970(void) {
    s32 i;

    if (D_8015F890) {
        return;
    }

    //! @todo increasing players past four would require increase this loop iterator.
    for (i = 0; i < 4; i++) {

        Player* player = &gPlayers[i];
        struct Controller* controller = &gControllers[i];

        if (!(player->type & PLAYER_HUMAN)) {
            continue;
        }
        if (player->type & PLAYER_CPU) {
            continue;
        }
        // Client-server: this loop hands hot-seat power to every local human - L_TRIG
        // cycles that player's camera and zeroes his controller, START pauses the game
        // with THIS controller's index. A guest kart is PLAYER_HUMAN on the host purely
        // so its networked pad drives its physics, so without this a guest pressing
        // START would pause the HOST's race (the START guard below only excludes this
        // machine being a guest, not a guest kart sitting on a host).
        if (NetHostGuestKart((s32) i)) {
            continue;
        }

        if (gActiveScreenMode != SCREEN_MODE_3P_4P_SPLITSCREEN) {
            if ((controller->buttonPressed & L_TRIG) && !(controller->button & R_TRIG)) {
                controller->buttonPressed &= 0xFFDF;

                D_800DC5A8++;
                if (D_800DC5A8 >= 3) {
                    D_800DC5A8 = 0;
                }
                play_sound2(SOUND_ACTION_PING);
                func_800029B0();
            }
        }
        // Netplay: the host owns pause. A guest pressing START does nothing
        // (NetPuppet mirrors the host's Pause packet into gIsGamePaused instead).
        if (!NetIsGuestClient() && (controller->buttonPressed & START_BUTTON) &&
            (!(controller->button & R_TRIG)) && (!(controller->button & L_TRIG))) {
            func_8028DF00();
            gIsGamePaused = (controller - gControllerOne) + 1;
            controller->buttonPressed = 0;
            func_800C9F90(1);
            gPauseTriggered = 1;
            if (gModeSelection == TIME_TRIALS) {
                if (gPlayerOne->type & (PLAYER_EXISTS | PLAYER_INVISIBLE_OR_BOMB)) {
                    func_80005AE8(gPlayerOne);
                }
                if (gPlayerTwo->type & (PLAYER_EXISTS | PLAYER_INVISIBLE_OR_BOMB)) {
                    func_80005AE8(gPlayerTwo);
                }
                if (gPlayerThree->type & (PLAYER_EXISTS | PLAYER_INVISIBLE_OR_BOMB)) {
                    func_80005AE8(gPlayerThree);
                }
            }
            return;
        }
    }

    if (gEnableDebugMode) {
        // Netplay: these D-pad lap-skip cheats write gLapCountByPlayerId directly
        // on the local machine, which would desync the lap counts between machines
        // if anyone triggered them mid-race. They are inert while a net session is
        // live; Debug Mode stays on for its logging, the cheats just cannot fire.
        if (gModeSelection != BATTLE && !NetplaySessionActive()) { // Skip laps
            if (gControllerOne->buttonPressed & U_JPAD) {
                gLapCountByPlayerId[0] = 2;
                play_sound2(SOUND_MENU_OPTION);
                printf("[race_logic.c] [func_8028F970] Skipped laps for player 1\n");
            }
            if (gControllerOne->buttonPressed & R_JPAD) {
                gLapCountByPlayerId[0] = 2;
                gLapCountByPlayerId[1] = 2;
                play_sound2(SOUND_MENU_OPTION);
                printf("[race_logic.c] [func_8028F970] Skipped laps for players 1 & 2\n");
            }
            if (gControllerOne->buttonPressed & D_JPAD) {
                for (size_t i = 0; i < NUM_PLAYERS; i++) {
                    gLapCountByPlayerId[i] = 2;
                }
                play_sound2(SOUND_MENU_OPTION);
                printf("[race_logic.c] [func_8028F970] Skipped laps for all players\n");
            }
        }
    }
}

void func_8028FBD4(void) {
    gGotoMode = START_MENU_FROM_QUIT;
    gRaceState = RACE_UNK;
    func_800CA330(25);
    func_800CA388(25);
    bDrawSkybox = true;
    D_800DC5B0 = 1;
    D_800DC5B8 = 0;
    D_802BA038 = 5;
}

#ifdef VERSION_EU
#define D_802BA038_SIZE 1600
#else
#define D_802BA038_SIZE 1920
#endif

void func_8028FC34(void) {
    if (D_802BA038 < 0) {
        D_802BA038 = D_802BA038_SIZE;
        return;
    }
    D_802BA038--;
    if (gControllerFive->buttonPressed != 0) {
        func_8028FBD4();
        gMenuSelection = START_MENU;
        return;
    }
    if (D_802BA038 == 0) {
        func_8028FBD4();
        gMenuSelection = LOGO_INTRO_MENU;
    }
}

void func_8028FCBC(void) {
    Player* ply = &gPlayers[0];
    s32 i;
    u32 phi_v0_4;

    if (gDemoUseController) {
        func_8028FC34();
    }
    // Netplay Grand Prix finale: the host has scored the last race and sent the
    // final totals, so both machines run the quit transition into the podium
    // ceremony (the same race -> ENDING hop the single-player cup finale uses)
    // instead of the single-player results screen (and its cup/save bookkeeping).
    // gGotoMode carries the destination: the quit countdown in func_802A38B4 sets
    // gGamestateNext from it, and the state flip runs setup_podium_ceremony, which
    // builds the podium straight off gCharacterIdByGPOverallRank - so the net
    // standings are pushed into that table first (NetFillPodiumCeremony). A net
    // ceremony has no engine-owned ending, so NetPuppet::Tick holds it for a beat
    // and then drops to the still-connected lobby. This sits above the switch
    // because a net race never reaches RACE_FINISHED: that state is only entered
    // from the VERSUS branches of func_8028EF28, which key on gPlayerCountSelection1
    // == 2/3/4, while a net session always races as a one-player field.
    if (NetGpShouldExitToLobby()) {
        NetFillPodiumCeremony();
        gIsInQuitToMenuTransition = 1;
        gQuitToMenuTransitionCounter = 5;
        gGotoMode = ENDING;
        gTourComplete = false;
        gRaceState = RACE_EXIT;
        return;
    }
    // v25 net Battle finale: the host declared the last kart standing and
    // broadcast BattleOver; both machines consume the one-shot flag here and
    // run the standard quit-to-menu transition back to the start menu, where
    // the still-connected lobby sits and the overlay shows the battle board.
    // Sits above the switch (a net race never reaches RACE_FINISHED) and after
    // the GP seam so a GP can never take the battle branch (a GP cannot start
    // a battle and vice versa). The session flips back to Lobby on consumption.
    if (NetBattleShouldExitToLobby()) {
        // Bug 36: hold the ended Battle scene instead of forcing everyone to the
        // main menu. The host opens the multiplayer menu to start another game.
        gRaceState = RACE_FINISHED;
        return;
    }
    if (NetBattleResultHold()) {
        gRaceState = RACE_FINISHED;
        return;
    }
    switch (gRaceState) {
        case RACE_INIT:
            if (!gDemoMode) {
                if (gModeSelection == GRAND_PRIX) {
                    play_sequence2(MUSIC_SEQ_START_GRID_GP_VS);
                    play_sound2(SOUND_ACTION_REV_ENGINE);
                    play_sound2(SOUND_ACTION_REV_ENGINE_2);
                } else {
                    play_sequence2(MUSIC_SEQ_START_GRID_TIME_ATTACK);
                }
            }
            func_80002DAC();
            gRaceState = RACE_SETUP;
            D_80150118 = 3.0f;
            // creditsRenderMode = 0; This is now set in GameCamera class
            D_802BA032 = 0;
            D_8015011E = 0;
            gCourseTimer = 0.0f;
            gVBlankTimer = 0.0f;
            D_800DC5B0 = 1;
            bDrawSkybox = true;
            D_802BA034 = 0.008f;
            D_8015F894 = 0;
            if (gScreenModeSelection != SCREEN_MODE_1P) {
                func_8005C64C(&D_8018D2AC);
            }
            for (i = 0; i < NUM_PLAYERS; i++) {
                if ((ply->type & PLAYER_EXISTS) == 0) {
                    continue;
                }
                ply->type |= PLAYER_START_SEQUENCE;
                ply++;
            }
            D_800DC5B8 = 1;

            break;
        case RACE_SETUP:
            func_8028F914();
            if (D_802BA034 == 1.0f) {
                if (gActiveScreenMode != SCREEN_MODE_1P) {
                    if (IsLuigiRaceway()) {
                        func_802A7940();
                    } else if (IsWarioStadium()) {
                        func_802A7728();
                    }
                }
                gRaceState = RACE_STAGING;
                D_800DC5B0 = 0;
                D_800DC5B8 = 1;
                CM_SpawnStarterLakitu(); // func_80078F64();
                if ((gModeSelection == TIME_TRIALS) && (bCourseGhostDisabled == 0)) {
                    phi_v0_4 = 0x1;
                    //! @warning this used to be < gCurrentCourseId
                    // Hopefully this is equivallent.
                    for (i = 0; i < (s32) TrackBrowser_GetTrackIndex(); i++) {
                        phi_v0_4 <<= 1;
                    }
                    if ((D_8015F890 == 0) && (!(D_800DC5AC & phi_v0_4))) {
                        func_80092630();
                        D_800DC5AC |= phi_v0_4;
                    }
                }
                if (gPlayerCountSelection1 == 3) {
                    func_800925A0();
                }
            }
            func_8028F4E8();
            break;
        case RACE_STAGING:
            if (gDemoMode) {
                start_race();
            }
            if ((gEnableDebugMode) && (gControllerFive->buttonPressed & Z_TRIG)) {
                start_race();
            }
            func_8028F4E8();
            break;
        case RACE_IN_PROGRESS:
            if (gModeSelection == BATTLE) {
                update_player_battle_status();
            } else {
                update_race_position_data();
                func_8028EF28();
            }
            func_8028F4E8();
            func_8028F970();
            break;
        case RACE_CALCULATE_RANKS:
            switch (gModeSelection) {
                case GRAND_PRIX:
                    func_8028F4E8();
                    update_race_position_data();
                    func_8028EF28();
                    func_8028F970();

                    switch (gScreenModeSelection) {
                        case SCREEN_MODE_1P:
                            D_802BA038 = 690;
                            gRaceState = RACE_FINISHED;
                            func_8028E298();
                            break;
                        case SCREEN_MODE_2P_SPLITSCREEN_HORIZONTAL:
                        case SCREEN_MODE_2P_SPLITSCREEN_VERTICAL:
                            if (((gPlayerOne->type & PLAYER_CINEMATIC_MODE) != 0) &&
                                ((gPlayerTwo->type & PLAYER_CINEMATIC_MODE) != 0)) {

                                if (gPlayerOne->currentRank < gPlayerTwo->currentRank) {
                                    gPlayerWinningIndex = 1;
                                } else {
                                    gPlayerWinningIndex = 0;
                                }

                                func_8028E298();
                                D_802BA038 = 600;
                                gRaceState = RACE_FINISHED;
                            }
                            break;
                    }
                    break;
                case VERSUS:
                    func_8028F4E8();
                    update_race_position_data();
                    func_8028EF28();
                    func_8028F970();
                    break;
                case TIME_TRIALS:
                    D_802BA038 = 360;
                    if (D_8015F890 != 0) {
                        gRaceState = RACE_EXIT;
                    } else {
                        gRaceState = RACE_FINISHED;
                    }
                    break;
            }
            break;
        case RACE_FINISHED:
            if (D_802BA038 != 0) {
                D_802BA038--;
            } else {
                switch (gModeSelection) {
                    case GRAND_PRIX:
                        if (D_80150120 != 0) {
                            func_8028E678();
                        } else if (gScreenModeSelection == SCREEN_MODE_1P) {
                            func_80092564();
                            gRaceState = RACE_EXIT;
                        } else {
                            func_8028E438();
                        }
                        break;
                    case TIME_TRIALS:
                        func_8028E678();
                        break;
                    case VERSUS:
                    case BATTLE:
                        func_8028E438();
                        break;
                }
            }
            func_8028F4E8();
            break;
        case RACE_UNK:
            func_8028F8BC();
            if (D_802BA034 <= 0) {
                gIsInQuitToMenuTransition = 1;
                gQuitToMenuTransitionCounter = 5;
                gTourComplete = false;
            }
            break;
        case RACE_EXIT:
            break;
    }
}

UNUSED void func_80290314(void) {
    gIsInQuitToMenuTransition = 1;
    gQuitToMenuTransitionCounter = 5;
    gGotoMode = START_MENU_FROM_QUIT;
    gTourComplete = false;
}

// Quit
void func_80290338(void) {
    gIsInQuitToMenuTransition = 1;
    gQuitToMenuTransitionCounter = 5;
    gGotoMode = MAIN_MENU_FROM_QUIT;
    gTourComplete = false;
}

// Driver Change
void func_80290360(void) {
    gIsInQuitToMenuTransition = 1;
    gQuitToMenuTransitionCounter = 5;
    gGotoMode = PLAYER_SELECT_MENU_FROM_QUIT;
    gTourComplete = false;
}

// Course Change
void func_80290388(void) {
    gIsInQuitToMenuTransition = 1;
    gQuitToMenuTransitionCounter = 5;
    gGotoMode = COURSE_SELECT_MENU_FROM_QUIT;
    gTourComplete = false;
}

// Retry
void func_802903B0(void) {
    gIsInQuitToMenuTransition = 1;
    gQuitToMenuTransitionCounter = 5;
    gGotoMode = RACING;
    gTourComplete = false;
    // Stop when retrying
    if(HMAS_IsPlaying(HMAS_MUSIC)) {
        HMAS_Stop(HMAS_MUSIC);
    }
}

void func_802903D8(Player* playerOne, Player* playerTwo) {
    // During the visual bomb-to-ghost transition the kart is already harmless:
    // do not apply another detonation or damage while the bomb is on screen.
    if (NetBattleGhostTransitionActive((s32) (playerOne - gPlayers)) ||
        NetBattleGhostTransitionActive((s32) (playerTwo - gPlayers))) {
        return;
    }
    f32 sp70 = (playerOne->boundingBoxSize + playerTwo->boundingBoxSize) - 5.0f;
    f32 temp_f0;
    f32 sp74;
    Vec3f sp60;
    Vec3f sp54;
    f32 temp_f0_2;
    f32 temp_f16;
    f32 temp_f2;
    s32 oneLocal;
    s32 twoLocal;

    f32 gFloatArray802B8790[] = { 1.2, 1.0, 0.9, 0.7, 2.0, 1.8, 0.9, 2.3 };

    // Netplay: a puppeted remote kart belongs to the machine that owns it - its
    // snapshots re-pose it every frame - so THIS machine may only write the karts
    // it drives. The overlap test still runs against the puppet's rendered pose,
    // which is the pose the local player is steering into, so every player feels
    // the bump on their OWN kart and each machine pushes its own kart clear:
    // separation happens for real, one half per machine, and no machine ever
    // fights a network pose. That is the whole bug this replaces: both machines
    // moved BOTH karts from overlap tests that disagree across the wire, so a
    // puppet was shoved off its snapshot path (through the rear-camera cull:
    // "I can't see him") and the 0x8000 bump, never crossing the wire, animated
    // on one screen only. Offline both karts are local: plain vanilla.
    oneLocal = !NetIsPuppetPlayer((s32) (playerOne - gPlayers));
    twoLocal = !NetIsPuppetPlayer((s32) (playerTwo - gPlayers));
    if (!oneLocal && !twoLocal) {
        return; // a pair this machine drives neither half of: not ours to resolve
    }

    f32 sp24 = gFloatArray802B8790[playerOne->characterId];
    f32 sp20 = gFloatArray802B8790[playerTwo->characterId];

    sp60[0] = playerOne->pos[0] - playerTwo->pos[0];
    sp60[1] = (playerOne->pos[1] - playerOne->boundingBoxSize) - (playerTwo->pos[1] - playerTwo->boundingBoxSize);
    sp60[2] = playerOne->pos[2] - playerTwo->pos[2];

    // What a bump DOES is decided from the relative velocity, and a remote puppet
    // deliberately has no player->velocity (writing it would feed vanilla's
    // ungated movement integrator - see NetPuppet::UpdatePuppets). Reading the
    // struct directly therefore meant "that kart is parked" for every remote kart,
    // so being rear-ended and being hit head-on were indistinguishable and both
    // got the gentlest possible push. Ask the netplay layer what that kart
    // actually moved; fall back to the engine's own vector for a kart this machine
    // simulates, which is what offline and the local half of every pair use.
    Vec3f velOne;
    Vec3f velTwo;
    if (!NetKartVelocity((s32) (playerOne - gPlayers), velOne)) {
        velOne[0] = playerOne->velocity[0];
        velOne[1] = playerOne->velocity[1];
        velOne[2] = playerOne->velocity[2];
    }
    if (!NetKartVelocity((s32) (playerTwo - gPlayers), velTwo)) {
        velTwo[0] = playerTwo->velocity[0];
        velTwo[1] = playerTwo->velocity[1];
        velTwo[2] = playerTwo->velocity[2];
    }

    sp54[0] = velTwo[0] - velOne[0];
    sp54[1] = velTwo[1] - velOne[1];
    sp54[2] = velTwo[2] - velOne[2];

    temp_f0 = sqrtf((sp60[0] * sp60[0]) + (sp60[1] * sp60[1]) + (sp60[2] * sp60[2]));

    if (temp_f0 < 0.1f) {
        return;
    }

    sp74 = temp_f0 - sp70;
    if (sp74 > 0) {
        return;
    }

    // THIS machine has confirmed an overlap, so log it before any branch can return
    // early. The point is the pair of logs, not one: if the other instance has no
    // matching line for the same tick, that machine's view of the two poses did not
    // even consider these karts touching, and the disagreement - not the response -
    // is what the player is seeing. Relative speed is recomputed here rather than
    // reusing temp_f0_2, which is only filled in further down, after the star and
    // bomb branches that return early (those contacts should be logged too).
    NetLogKartContact((s32) (playerOne - gPlayers), (s32) (playerTwo - gPlayers), temp_f0, sp70, -sp74,
                      sqrtf((sp54[0] * sp54[0]) + (sp54[1] * sp54[1]) + (sp54[2] * sp54[2])), oneLocal, twoLocal);

    if (playerOne->type & PLAYER_UNKNOWN_0x40) {
        if (playerTwo->type & PLAYER_UNKNOWN_0x40) {
            // v25 net Battle audit: a ghost-bomb pair. Each machine resolves
            // ONLY its own kart's reset (func_8008FC1C -> BattleGhost event);
            // the victim rule does not apply to a bomb-vs-bomb touch.
            if (NetBattleDebugEnabled()) {
                char line[192];
                snprintf(line, sizeof(line), "ghost contact pair %d+%d bomb+bomb local=%d/%d action=reset-both",
                         (int) (playerOne - gPlayers), (int) (playerTwo - gPlayers), (int) oneLocal,
                         (int) twoLocal);
                NetBattleLog(line);
            }
            if (oneLocal) {
                func_8008FC1C(playerOne);
            }
            if (twoLocal) {
                func_8008FC1C(playerTwo);
            }
            func_800C9060((playerTwo - gPlayerOne), 0x19008001U);
            return;
        } else {
            // v25 net Battle audit: bomb vs live kart. The live kart's OWNER
            // machine raises VERTICAL_TUMBLE_TRIGGER (which pops its balloon on
            // that machine, where the count is authoritative); the bomb's owner
            // machine resets the bomb and announces it via BattleGhost.
            if (NetBattleDebugEnabled()) {
                char line[192];
                snprintf(line, sizeof(line), "ghost contact pair %d+%d bomb+live local=%d/%d action=tumble+reset",
                         (int) (playerOne - gPlayers), (int) (playerTwo - gPlayers), (int) oneLocal,
                         (int) twoLocal);
                NetBattleLog(line);
            }
            if (twoLocal) {
                // v26 Battle hit feed: rising-edge only so one overlap contact
                // cannot spam the banner/counters every tick it lingers.
                if (!(playerTwo->triggers & VERTICAL_TUMBLE_TRIGGER)) {
                    NetReportBattleHit((s32) (playerOne - gPlayers), (s32) (playerTwo - gPlayers),
                                       NET_BATTLE_HIT_GHOST_BOMB);
                }
                playerTwo->triggers |= VERTICAL_TUMBLE_TRIGGER;
            } else if (oneLocal) {
                // Bugfix 2026-12-19: the victim is a puppet on THIS machine; its
                // owner can miss this overlap (buffered puppet bomb pose), so
                // the bomb's owner announces the detonation here and the
                // victim's owner raises the tumble on receipt (ApplyRemoteItems).
                NetReportBattleHit((s32) (playerOne - gPlayers), (s32) (playerTwo - gPlayers),
                                   NET_BATTLE_HIT_GHOST_BOMB);
            }
            if (oneLocal) {
                // Bug 21: the bomb also stumbles/launches with the target before
                // its owner starts the bomb-to-ghost transition.
                playerOne->triggers |= VERTICAL_TUMBLE_TRIGGER;
                func_8008FC1C(playerOne);
            }
            func_800C9060((playerTwo - gPlayerOne), 0x19008001U);
        }
    } else if (playerTwo->type & PLAYER_UNKNOWN_0x40) {
        // Mirror of the bomb-one branch for the other operand order.
        if (NetBattleDebugEnabled()) {
            char line[192];
            snprintf(line, sizeof(line), "ghost contact pair %d+%d live+bomb local=%d/%d action=tumble+reset",
                     (int) (playerOne - gPlayers), (int) (playerTwo - gPlayers), (int) oneLocal, (int) twoLocal);
            NetBattleLog(line);
        }
        if (oneLocal) {
            if (!(playerOne->triggers & VERTICAL_TUMBLE_TRIGGER)) {
                NetReportBattleHit((s32) (playerTwo - gPlayers), (s32) (playerOne - gPlayers),
                                   NET_BATTLE_HIT_GHOST_BOMB);
            }
            playerOne->triggers |= VERTICAL_TUMBLE_TRIGGER;
        } else if (twoLocal) {
            // Bugfix 2026-12-19 parity with the bomb+live branch above: this
            // machine owns the bomb but not the live victim -> announce the
            // detonation for the victim's owner.
            NetReportBattleHit((s32) (playerTwo - gPlayers), (s32) (playerOne - gPlayers),
                               NET_BATTLE_HIT_GHOST_BOMB);
        }
        if (twoLocal) {
            // Bug 21: give the bomb's owner the same mutual launch reaction as
            // the target before beginning the transition.
            playerTwo->triggers |= VERTICAL_TUMBLE_TRIGGER;
            func_8008FC1C(playerTwo);
        }
        func_800C9060(playerOne - gPlayerOne, 0x19008001U);
        return;
    }
    // Battle bomb/star handling and the bump effect above all mutate a kart, so
    // each is gated on that kart being ours. A puppet's mirrored STAR_EFFECT bit
    // is still authoritative enough to judge the contact; the tumble it inflicts
    // lands on the kart this machine drives, and the owner's machine judges the
    // same contact on its own half a frame later.
    if (playerOne->effects & 0x200) {
        if (!(playerTwo->effects & 0x200) && twoLocal) {
            // v26 Battle hit feed: rising edge only, so a star kart bumping
            // the same kart for several ticks announces/counts one hit.
            if (!(playerTwo->triggers & HIT_BY_STAR_TRIGGER)) {
                NetReportBattleHit((s32) (playerOne - gPlayers), (s32) (playerTwo - gPlayers), NET_BATTLE_HIT_STAR);
            }
            playerTwo->triggers |= HIT_BY_STAR_TRIGGER;
        }
    } else if (playerTwo->effects & 0x200) {
        if (oneLocal) {
            if (!(playerOne->triggers & HIT_BY_STAR_TRIGGER)) {
                NetReportBattleHit((s32) (playerTwo - gPlayers), (s32) (playerOne - gPlayers), NET_BATTLE_HIT_STAR);
            }
            playerOne->triggers |= HIT_BY_STAR_TRIGGER;
        }
    } else {
        if (oneLocal) {
            playerOne->effects |= 0x8000;
            gBattleBumpPartnerPid[playerOne - gPlayers] = (s32) (playerTwo - gPlayers);
        }
        if (twoLocal) {
            playerTwo->effects |= 0x8000;
            gBattleBumpPartnerPid[playerTwo - gPlayers] = (s32) (playerOne - gPlayers);
        }
    }
    temp_f0_2 = sqrtf((sp54[0] * sp54[0]) + (sp54[1] * sp54[1]) + (sp54[2] * sp54[2]));
    sp60[0] /= temp_f0;
    sp60[1] /= temp_f0;
    sp60[2] /= temp_f0;
    if (temp_f0_2 < 0.2f) {
        // Karts nearly stationary relative to each other: separation is a hard
        // reposition, exactly the case that must never touch a remote-owned kart
        // (it is what shoved the puppet through the camera cull). Each machine
        // parks its OWN kart at the contact distance from the other one.
        //
        // Do not "soften" this into a velocity push. That was tried and measured
        // (2026-12-02, one instrumented classic race): real contacts only reach
        // 0.3-1.5 units of penetration, so a penetration-proportional push works
        // out at 0.04-0.11 units/tick while a kart travels ~1.85 units/tick. Two
        // percent of kart speed, replacing an instant separation - a strictly
        // weaker reaction that lets a jammed pair keep dragging, which is what it
        // did. The branch is also rare (9 overlap events in two minutes).
        temp_f0 = (playerOne->boundingBoxSize + playerTwo->boundingBoxSize) * 0.55f;
        if (oneLocal) {
            playerOne->pos[0] = playerTwo->pos[0] + (sp60[0] * temp_f0);
            playerOne->pos[1] = playerTwo->pos[1] + (sp60[1] * temp_f0);
            playerOne->pos[2] = playerTwo->pos[2] + (sp60[2] * temp_f0);
        }
        if (twoLocal) {
            playerTwo->pos[0] -= temp_f0 * sp60[0];
            playerTwo->pos[1] -= temp_f0 * sp60[1];
            playerTwo->pos[2] -= temp_f0 * sp60[2];
        }
        return;
    } else {
        temp_f16 = ((sp60[0] * sp54[0]) + (sp60[1] * sp54[1]) + (sp60[2] * sp54[2])) / temp_f0_2;
    }
    temp_f0_2 = temp_f0_2 * temp_f16 * 0.85;
    if (oneLocal && (playerOne->effects & 0x200) != 0x200) {
        temp_f2 = (temp_f0_2 * sp20) / sp24;
        playerOne->velocity[0] += sp60[0] * temp_f2;
        playerOne->velocity[1] += sp60[1] * temp_f2;
        playerOne->velocity[2] += sp60[2] * temp_f2;
        playerOne->pos[0] -= sp60[0] * sp74 * 0.5f;
        playerOne->pos[1] -= sp60[1] * sp74 * 0.5f;
        playerOne->pos[2] -= sp60[2] * sp74 * 0.5f;
    }
    if (twoLocal && (playerTwo->effects & 0x200) != 0x200) {
        temp_f2 = (temp_f0_2 * sp24) / sp20;
        playerTwo->velocity[0] -= sp60[0] * temp_f2;
        playerTwo->velocity[1] -= sp60[1] * temp_f2;
        playerTwo->velocity[2] -= sp60[2] * temp_f2;
        playerTwo->pos[0] += sp60[0] * sp74 * 0.5f;
        playerTwo->pos[1] += sp60[1] * sp74 * 0.5f;
        playerTwo->pos[2] += sp60[2] * sp74 * 0.5f;
    }
    if (playerOne->type & PLAYER_HUMAN) {
        func_800C9060((playerOne - gPlayerOne), 0x19008001U);
        return;
    }
    if (playerTwo->type & PLAYER_HUMAN) {
        func_800C9060((playerTwo - gPlayerOne), 0x19008001U);
    }
}

void func_802909F0(void) {
    Player* ply;
    Player* ply2;
    s32 i;
    s32 k;

    // Fresh tick for the Battle bump-partner record (also stale-proof: a tick
    // with no kart contact reads -1 and never fires a phantom bump hit).
    for (i = 0; i < NUM_PLAYERS; i++) {
        gBattleBumpPartnerPid[i] = -1;
    }
    for (i = 0; i < 7; i++) {
        ply = &gPlayers[i];

        if ((ply->type & PLAYER_EXISTS) && (!(ply->effects & 0x80000000)) &&
            (!(ply->type & PLAYER_INVISIBLE_OR_BOMB)) && (!(ply->effects & 0x4000000))) {

            for (k = i + 1; k < NUM_PLAYERS; k++) {
                ply2 = &gPlayers[k];

                if ((ply2->type & PLAYER_EXISTS) && (!(ply2->effects & 0x80000000)) &&
                    (!(ply2->type & PLAYER_INVISIBLE_OR_BOMB)) && (!(ply2->effects & 0x4000000))) {

                    // func_802903D8 owns the netplay half of this: it resolves the
                    // contact for whichever of the two karts this machine drives,
                    // and skips the pair entirely if it drives neither.
                    func_802903D8(ply, ply2);
                }
            }
        }
    }
}

void func_80290B14(void) {

    // Paused path. The rank sync it needs happens inside func_80059C50.
    func_80059C50();

    switch (gActiveScreenMode) {
        case SCREEN_MODE_1P:
            func_8001EE98(gPlayerOne, camera1, 0);
            break;
        case SCREEN_MODE_2P_SPLITSCREEN_HORIZONTAL:
        case SCREEN_MODE_2P_SPLITSCREEN_VERTICAL:
            func_8001EE98(gPlayerOne, camera1, 0);
            func_8001EE98(gPlayerTwo, camera2, 1);
            break;
        case SCREEN_MODE_3P_4P_SPLITSCREEN:
            func_8001EE98(gPlayerOne, camera1, 0);
            func_8001EE98(gPlayerTwo, camera2, 1);
            func_8001EE98(gPlayerThree, camera3, 2);
            func_8001EE98(gPlayerFour, camera4, 3);
            break;
    }
}
