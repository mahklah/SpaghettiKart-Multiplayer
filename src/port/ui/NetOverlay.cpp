#include "NetOverlay.h"

#include <algorithm>
#include <chrono>
#include <cfloat>
#include <cstdio>
#include <cstring>

#include <imgui.h>
#include <libultraship/libultraship.h>
#include <fast/Fast3dGui.h>
#include <ship/Context.h>
#include <ship/controller/controldeck/ControlDeck.h>
#include <ship/controller/controldevice/controller/Controller.h>
#include <ship/controller/controldevice/controller/ControllerButton.h>
#include <ship/window/gui/IconsFontAwesome4.h>

#include "engine/network/NetFeed.h"
#include "engine/network/NetPuppet.h"
#include "engine/network/NetSession.h"
#include "port/Game.h" // gTrackRegistry, TrackInfo (map-by-map recap names)

extern "C" int NetBattleDebugEnabled(void);
extern "C" void NetBattleLog(const char* line);

extern "C" {
#include "defines.h" // PLAYER_EXISTS, NUM_PLAYERS
#include "main.h"    // gPlayers, Player
#include "menu_items.h" // gCharacterCelebrateAnimation, gCharacterDefeatAnimation
#include "spawn_players.h" // NetplayGridSpawnSeq
#include "racing/race_logic.h" // gRaceState, RACE_*
#include "code_800029B0.h" // gTimePlayerLastTouchedFinishLine
#include "code_80005FD0.h" // gLapCountByPlayerId
#include "code_80057C60.h" // D_8018D320 (race lap distance)
extern s16 gPlayerBalloonCount[]; // v25 net Battle live balloon counts
}

namespace SK::Net {

namespace {

// One text row of the rank list.
struct RankRow {
    int16_t rank;
    int pid;
    bool human;
    uint8_t character;
    char name[kMaxNameLen];
};

// The overlay only makes sense while a race is live on this machine. A
// spectator (client, race running elsewhere, no scene here) gets neither list
// nor banners yet: its scene never built, so there is no field to rank.
bool SessionRacesHere(NetSession& net) {
    if (net.GetRole() == Role::Offline || net.IsSpectator()) {
        return false;
    }
    // A GP intermission still shows the field: both machines sit on the finished
    // race with the points panel until the next track loads underneath.
    return net.RaceSceneLive();
}

// The human driver currently wearing this character, or nullptr when only a CPU
// filler does. The grid roster survives the race scene, so the finale can still
// say WHO won, not just which kart did.
const char* DriverForChar(NetSession& net, uint8_t character) {
    for (uint8_t s = 0; s < kMaxPlayers; s++) {
        if (net.Slot(s).used && net.Slot(s).character == character) {
            return net.Slot(s).name[0] ? net.Slot(s).name : "Player";
        }
    }
    return nullptr;
}

// The HUD boxes scale with the WINDOW, not just the UI-scale setting (owner:
// "same size no matter the window size"). win is 1.0 at 600 px of work height
// and grows with the screen; every box is then drawn at fs px through the font
// API, because ImGui's own text widgets render at the unscaled size and would
// stop matching the layout. TextW/LineH/DrawScaledText are that pair.
float WindowScale() {
    return std::clamp(ImGui::GetMainViewport()->WorkSize.y / 600.0f, 1.0f, 3.0f);
}

float TextW(ImFont* font, float fs, const char* s) {
    return font != nullptr ? font->CalcTextSizeA(fs, FLT_MAX, 0.0f, s).x : ImGui::CalcTextSize(s).x;
}

float LineH(ImFont* font, float fs) {
    if (font != nullptr && font->FontSize > 0.0f) {
        return (font->Ascent + font->Descent) * (fs / font->FontSize);
    }
    return ImGui::GetTextLineHeight();
}

// Show the physical inputs assigned to a logical button in the player's config.
// Prefer keyboard and gamepad mappings; other input types are not useful here.
std::string MappedButtonLabel(CONTROLLERBUTTONS_T bitmask, const char* fallback) {
    auto deck = Ship::Context::GetRawInstance()->GetControlDeck();
    if (deck == nullptr) {
        return fallback;
    }
    auto controller = deck->GetControllerByPort(0);
    if (controller == nullptr) {
        return fallback;
    }
    auto button = controller->GetButton(bitmask);
    if (button == nullptr) {
        return fallback;
    }

    auto mappings = button->GetAllButtonMappings();
    std::vector<std::string> ids;
    for (const auto& [id, mapping] : mappings) {
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());

    std::vector<std::string> names;
    for (const auto deviceType : {Ship::PhysicalDeviceType::Keyboard, Ship::PhysicalDeviceType::SDLGamepad}) {
        for (const auto& id : ids) {
            const auto& mapping = mappings[id];
            if (mapping == nullptr || mapping->GetPhysicalDeviceType() != deviceType) {
                continue;
            }
            std::string name = mapping->GetPhysicalInputName();
            // SDL's Start mapping is a toolbar icon; use the readable logical name.
            if (bitmask == BTN_START && name.find(ICON_FA_BARS) != std::string::npos) {
                name = "Start";
            }
            if (!name.empty() && std::find(names.begin(), names.end(), name) == names.end()) {
                names.push_back(name);
            }
        }
    }

    std::string label;
    for (const auto& name : names) {
        if (!label.empty()) {
            label += "/";
        }
        label += name;
    }
    return label.empty() ? fallback : label;
}

std::string ScoreScreenCloseLabel() {
    return "Close (Start: " + MappedButtonLabel(BTN_START, "Start") +
           " | B: " + MappedButtonLabel(BTN_B, "B") + ")";
}

bool ScoreScreenClosePressed() {
    // START or B, using the player's existing logical controller mapping.
    return (gControllerOne->buttonPressed & (BTN_START | BTN_B)) != 0;
}

// One line at the panel's scaled size, at the window cursor (the caller
// advances the cursor itself with a Dummy of LineH size).
void DrawScaledText(ImDrawList* dl, ImFont* font, float fs, const char* s, const ImVec4& color) {
    dl->AddText(font, fs, ImGui::GetCursorScreenPos(), ImGui::GetColorU32(color), s);
}

// A character's identity color (Mario red, Luigi green, ...) as used by every
// board that names a character. kCharacterColors is the single source.
ImVec4 CharacterColor(uint8_t character) {
    const uint8_t* rgb = kCharacterColors[character < kNumCharacters ? character : 0];
    return ImVec4(rgb[0] / 255.0f, rgb[1] / 255.0f, rgb[2] / 255.0f, 1.0f);
}

// Grand Prix finale. The race scene can only be left through the engine's quit-
// to-menu transition, so after the last race both machines land on the title
// menu with their session still up - and the settings-window scoreboard nobody
// has open is the only thing standing between them and a bare title screen.
// So the final standings are drawn here instead: centred, gold-bordered, on the
// foreground list (it sits on top of the vanilla menus), for as long as the
// session lives. Leave clears it; a new Grand Prix replaces it.
// Track hash -> display name, resolved through the local registry the same way
// the puppet layer resolves a race's track. Falls back to "map N" when a hash
// has no local entry (a map that machine has not installed).
const char* MapNameForHash(uint32_t hash, uint8_t race, char* fallback, size_t fallbackSize) {
    for (const TrackInfo* info : gTrackRegistry.GetAllInfo()) {
        if (info != nullptr && Fnv1a(info->ResourceName.c_str()) == hash) {
            return info->Name.empty() ? info->ResourceName.c_str() : info->Name.c_str();
        }
    }
    snprintf(fallback, fallbackSize, "map %d", (int) race + 1);
    return fallback;
}

uint64_t SteadyMs(); // defined below with the other layout helpers
float ChampionshipWidth(NetSession& net, const uint8_t (&order)[kNumCharacters], uint8_t n, ImFont* font, float fs);
void DrawChampionshipRows(NetSession& net, const uint8_t (&order)[kNumCharacters], uint8_t n, ImFont* font, float fs);

static bool sBattleResultMenuOpened = false;

// Open the host's multiplayer page after a Battle result while leaving the
// frozen scene loaded for everyone. CloseMenuWhenRaceStarts still hides it on
// the next Start so the new race is not obstructed.
void OpenMultiplayerMenu(NetSession& net) {
    if ((!net.BattleResultHold() && net.GetState() != SessionState::Lobby) || sBattleResultMenuOpened) {
        return;
    }
    if (net.GetRole() != Role::Host) {
        return;
    }
    sBattleResultMenuOpened = true;
    CVarSetString("gSettings.Menu.ActiveHeader", "Enhancements");
    CVarSetString("gSettings.Menu.EnhancementsSidebarSection", "Multiplayer");
    CVarSave();
    auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
    if (gui && gui->GetMenu() && !gui->GetMenu()->IsVisible()) {
        gui->GetMenu()->Show();
    }
}

void CloseMenuWhenRaceStarts(NetSession& net) {
    static uint32_t sClosedForStartSeq = 0;
    const uint32_t seq = net.StartSeq();
    if (seq == 0 || seq == sClosedForStartSeq) {
        return; // no race armed yet, or already closed for this one
    }
    sClosedForStartSeq = seq;
    auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
    if (gui && gui->GetMenu() && gui->GetMenu()->IsVisible()) {
        gui->GetMenu()->Hide();
    }
}

// "The host left" banner. Drawn from the session's disconnect notice (which
// survives Leave(), unlike the status line) so the player who was kicked into a
// dead session always learns WHY, wherever they are standing: on the menu, in
// the multiplayer window's place, regardless of the overlay toggle.
void DrawDisconnectNotice(NetSession& net) {
    static constexpr uint64_t kNoticeMs = 8000;
    const uint64_t born = net.DisconnectNoticeMs();
    if (born == 0 || SteadyMs() - born > kNoticeMs) {
        return;
    }
    // Host-lost: land the client on the main menu with the multiplayer page open
    // (owner request 2026-12-12). The game-side reaction in NetPuppet::Tick
    // starts the quit-to-menu transition; this side opens the Spaghetti menu and
    // points it at the Multiplayer sidebar so the next session is one click away.
    // Latched per notice stamp so it fires once, not every frame of the banner.
    static uint64_t sOpenedForNoticeMs = 0;
    if (born != sOpenedForNoticeMs) {
        sOpenedForNoticeMs = born;
        CVarSetString("gSettings.Menu.ActiveHeader", "Enhancements");
        CVarSetString("gSettings.Menu.EnhancementsSidebarSection", "Multiplayer");
        CVarSave();
        auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
        if (gui && gui->GetMenu() && !gui->GetMenu()->IsVisible()) {
            gui->GetMenu()->ToggleVisibility();
        }
    }
    ImFont* font = ImGui::GetFont();
    const float fs = ImGui::GetFontSize() * WindowScale();
    const char* text = net.DisconnectNotice();
    const ImVec2 vp = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    const ImVec2 ts(TextW(font, fs, text), LineH(font, fs));
    const float padX = 14.0f * WindowScale();
    const float padY = 8.0f * WindowScale();
    const ImVec2 top(vp.x + (vs.x - ts.x) * 0.5f - padX, vp.y + vs.y * 0.30f);
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const ImVec2 bot(top.x + ts.x + 2.0f * padX, top.y + ts.y + 2.0f * padY);
    fg->AddRectFilled(top, bot, ImGui::GetColorU32(ImVec4(0.10f, 0.05f, 0.06f, 0.92f)), 6.0f * WindowScale());
    fg->AddRect(top, bot, ImGui::GetColorU32(ImVec4(0.95f, 0.35f, 0.30f, 0.95f)), 6.0f * WindowScale(), 0,
                2.0f * WindowScale());
    fg->AddText(font, fs, ImVec2(top.x + padX, top.y + padY), ImGui::GetColorU32(ImVec4(1.0f, 0.80f, 0.78f, 1.0f)),
                text);
}

void DrawGrandPrixFinale(NetSession& net) {
    static bool sDismissed = false;
    static float scrollOffset = 0.0f;
    if (net.GetRole() == Role::Offline) {
        sDismissed = false;
        scrollOffset = 0.0f;
        return;
    }
    if (net.GpActive()) {
        sDismissed = false; // a new Grand Prix is running: the next finale shows again
        scrollOffset = 0.0f;
        return;             // mid-GP: the points panel lives in the race box instead
    }
    uint8_t order[kNumCharacters];
    const uint8_t n = net.GpStandings(order);
    if (n == 0) {
        return; // no Grand Prix has concluded on this session
    }
    // Shelf life: the finale is the GP's history, and a race started AFTER the
    // GP closes that chapter (owner report: the old scoreboard "did not reset"
    // into a fresh Versus). StartSeq counts every armed race identically on
    // both machines, so this cuts over at the same race for both screens.
    if (net.GpEndStartSeq() != 0 && net.StartSeq() > net.GpEndStartSeq()) {
        return;
    }

    // Eligibility from the LOCAL engine state only. Every earlier version keyed
    // off session bookkeeping (mState == Racing, the puppet layer's ceremony
    // flag) and the host's board kept losing to a flag whose lifecycle that
    // exit path owns; whether this machine is standing on a menu is a fact the
    // game state already knows, identically on both rigs.
    const bool inScene = gGamestate == RACING || gGamestate == ENDING || gGamestate == CREDITS_SEQUENCE;
    if (inScene || sDismissed) {
        return;
    }

    // Change-only diagnostic, emitted whenever a concluded GP exists so a
    // reject reason stays visible (host LAN: "board never appears").
    struct FinaleGates {
        int gamestate;
        bool dismissed;
        uint8_t standings;
    };
    static FinaleGates lastGates = { -1, false, 0xFF };
    const FinaleGates gates{ (int) gGamestate, sDismissed, n };
    if (gates.gamestate != lastGates.gamestate || gates.dismissed != lastGates.dismissed ||
        gates.standings != lastGates.standings) {
        printf("[net] finale: gamestate=%d dismissed=%d standings=%d role=%d\n", gates.gamestate,
               (int) gates.dismissed, (int) gates.standings, (int) net.GetRole());
        fflush(stdout);
        lastGates = gates;
    }

    ImFont* font = ImGui::GetFont();
    const float win = WindowScale();
    const float fs = ImGui::GetFontSize() * win * 0.85f; // a wider table, so a smaller face
    const float scale = (font != nullptr && font->FontSize > 0.0f ? font->FontSize / 18.0f : 1.0f) * win;
    const float lineH = LineH(font, fs) + ImGui::GetStyle().ItemSpacing.y;

    char lines[3 + kNumCharacters + kMaxGpTracks * (2 + 5)][128];
    int count = 0;
    snprintf(lines[count], sizeof(lines[0]), "GRAND PRIX - final standings (%d races)", (int) net.GpNumRaces());
    float widest = TextW(font, fs, lines[count]);
    count++;
    for (uint8_t i = 0; i < n; i++) {
        const uint8_t c = order[i];
        const char* driver = DriverForChar(net, c);
        snprintf(lines[count], sizeof(lines[0]), "%d. %-8s %-14s %3u pts", (int) i + 1, kCharacterNames[c],
                 driver != nullptr ? driver : "CPU", (unsigned) net.GpPointsByChar(c));
        widest = std::max(widest, TextW(font, fs, lines[count]));
        count++;
    }

    // Map-by-map recap: who scored where on each course, with the crossing time
    // of the karts that actually crossed (a kart the closing timer placed shows
    // dashes). Only the point-paying places get rows; the tail collapses so an
    // 8-kart grid on 8 tracks still fits a screen.
    const uint8_t races = std::min<uint8_t>(net.GpRacesPlayed(), net.GpNumRaces());
    for (uint8_t r = 0; r < races; r++) {
        lines[count][0] = 0;
        count++; // spacer
        char fallback[24];
        const char* mapName = MapNameForHash(net.GpTrackHash(r), r, fallback, sizeof(fallback));
        snprintf(lines[count], sizeof(lines[0]), "Map %d - %s", (int) r + 1, mapName);
        widest = std::max(widest, TextW(font, fs, lines[count]));
        count++;

        // This race's participants, sorted by the place the host stamped.
        uint8_t chars[kNumCharacters];
        uint8_t places[kNumCharacters];
        uint8_t m = 0;
        for (uint8_t i = 0; i < n; i++) {
            const uint8_t place = net.GpRacePlaceOfChar(r, order[i]);
            if (place == kNoSlot) {
                continue; // not on this grid (joined late, or a spare character)
            }
            uint8_t at = m++;
            while (at > 0 && places[at - 1] > place) {
                places[at] = places[at - 1];
                chars[at] = chars[at - 1];
                at--;
            }
            places[at] = place;
            chars[at] = order[i];
        }
        uint8_t shown = 0;
        while (shown < m && shown < 4) { // places 1-4 are the ones that score
            const uint8_t c = chars[shown];
            const uint32_t timeCs = net.GpRaceTimeCs(r, c);
            char timeStr[16];
            if (timeCs != 0) {
                GpFormatTime(timeCs, timeStr, sizeof(timeStr));
            } else {
                snprintf(timeStr, sizeof(timeStr), "--:--.--"); // placed by the closing timer
            }
            const char* driver = DriverForChar(net, c);
            snprintf(lines[count], sizeof(lines[0]), "  %d. %-8s %-14s %9s  +%u", (int) places[shown] + 1,
                     kCharacterNames[c], driver != nullptr ? driver : "CPU", timeStr,
                     (unsigned) net.GpPointsForPlace(places[shown]));
            widest = std::max(widest, TextW(font, fs, lines[count]));
            count++;
            shown++;
        }
        if (shown < m) {
            snprintf(lines[count], sizeof(lines[0]), "  5+. %s", "rest of the grid (no points)");
            widest = std::max(widest, TextW(font, fs, lines[count]));
            count++;
        }
    }

    snprintf(lines[count], sizeof(lines[0]),
             "Click Close or press Start or B - Settings > Multiplayer: new Grand Prix, or Leave");
    widest = std::max(widest, TextW(font, fs, lines[count]));
    count++;

    const float px = 22.0f * scale;
    const float py = 16.0f * scale;
    const float blockW = widest + 2.0f * px;
    const ImVec2 vp = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    const float scrollableCount = (float) std::max(0, count - 1);
    const float fullH = scrollableCount * lineH + 2.0f * lineH + 2.0f * py;
    const float maxBlockH = std::max(2.0f * lineH, vs.y - 2.0f * py);
    const float blockH = std::min(fullH, maxBlockH);
    // Reserve one line for the close/header row and one for the fixed hint.
    const float listH = std::max(0.0f, blockH - 2.0f * lineH - 2.0f * py);
    const float maxScroll = std::max(0.0f, scrollableCount * lineH - listH);
    scrollOffset = std::clamp(scrollOffset, 0.0f, maxScroll);
    const ImU32 hintColor = ImGui::GetColorU32(ImVec4(0.62f, 0.64f, 0.70f, 1.0f));
    const ImVec2 top(vp.x + (vs.x - blockW) * 0.5f, vp.y + std::max(py, (vs.y - blockH) * 0.12f));

    ImDrawList* fg = ImGui::GetForegroundDrawList();
    fg->AddRectFilled(top, ImVec2(top.x + blockW, top.y + blockH),
                      ImGui::GetColorU32(ImVec4(0.03f, 0.03f, 0.05f, 0.92f)), 10.0f * scale);
    fg->AddRect(top, ImVec2(top.x + blockW, top.y + blockH), ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 0.55f)),
                10.0f * scale, 0, 1.5f * scale);

    const std::string closeLabel = ScoreScreenCloseLabel();
    const ImVec2 dismissSize(TextW(font, fs * 0.65f, closeLabel.c_str()), fs * 0.65f);
    const ImVec2 dismissPos(top.x + blockW - px - dismissSize.x, top.y + py);
    if (ImGui::IsMouseHoveringRect(top, ImVec2(top.x + blockW, top.y + blockH))) {
        scrollOffset = std::clamp(scrollOffset - ImGui::GetIO().MouseWheel * lineH * 2.0f, 0.0f, maxScroll);
    }
    const bool closePressed = ScoreScreenClosePressed() || (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        ImGui::IsMouseHoveringRect(dismissPos, ImVec2(dismissPos.x + dismissSize.x + 8.0f * scale,
                                                      dismissPos.y + dismissSize.y + 4.0f * scale)));
    fg->AddRectFilled(dismissPos, ImVec2(dismissPos.x + dismissSize.x + 8.0f * scale,
                                         dismissPos.y + dismissSize.y + 4.0f * scale),
                      ImGui::GetColorU32(ImVec4(0.2f, 0.2f, 0.24f, 1.0f)), 3.0f * scale);
    fg->AddText(font, fs * 0.65f, dismissPos, ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)),
                closeLabel.c_str());
    if (closePressed) {
        sDismissed = true;
        scrollOffset = 0.0f;
        return;
    }

    fg->PushClipRect(ImVec2(top.x, top.y + py + lineH),
                     ImVec2(top.x + blockW, top.y + py + lineH + listH), true);
    float y = top.y + py + lineH - scrollOffset;
    for (int i = 0; i < count - 1; i++) {
        ImU32 col;
        if (i == 0) {
            col = ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 1.0f)); // heading
        } else if (i >= 1 && i <= (int) n) {
            col = ImGui::GetColorU32(CharacterColor(order[i - 1])); // standings: identity colors
        } else if (lines[i][0] == 0) {
            col = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 0.0f)); // spacer
        } else if (lines[i][0] == 'M' && lines[i][1] == 'a' && lines[i][2] == 'p') {
            col = ImGui::GetColorU32(ImVec4(0.60f, 0.85f, 1.0f, 1.0f)); // map header
        } else if (i == count - 1) {
            col = ImGui::GetColorU32(ImVec4(0.62f, 0.64f, 0.70f, 1.0f)); // the hint
        } else if (lines[i][0] == ' ' && lines[i][1] == ' ') {
            // A per-map place row "  N. <name> ...": built as "  %d. %-8s" with
            // single-digit places, so the (left-justified, %-8s) name always
            // starts at offset 5. Match it against the name table for the color.
            col = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            for (uint8_t c = 0; c < kNumCharacters; c++) {
                if (strncmp(lines[i] + 5, kCharacterNames[c], strlen(kCharacterNames[c])) == 0) {
                    col = ImGui::GetColorU32(CharacterColor(c));
                    break;
                }
            }
        } else {
            col = ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        }
        fg->AddText(font, fs, ImVec2(top.x + px, y), col, lines[i]);
        y += lineH;
    }
    fg->PopClipRect();
    fg->AddText(font, fs, ImVec2(top.x + px, top.y + py + lineH + listH), hintColor, lines[count - 1]);
}

// Net Battle uses the original N64 face animations, but its result list is a
// net-specific adaptation: the stock menu is four-player-only and its counters
// do not contain the elimination order. Keep this path net-only; offline Battle
// keeps its stock results menu and winner zoom.
constexpr int kBattleResultColumns = 4;

struct BattleResultRow {
    uint8_t slot = kNoSlot;
    uint8_t character = 0;
    uint8_t rank = kNoSlot;
    uint8_t hits = 0;
    int8_t balloonsRemaining = -1;
    uint32_t aliveCentiseconds = 0;
    uint32_t points = 0;
    bool winner = false;
    char name[kMaxNameLen] = "";
    char totalTime[16] = "";
    char lapTimes[3][16] = {};
};

uint8_t BattleStartMask(NetSession& net) {
    uint8_t mask = net.StartMask();
    if (mask == 0) {
        for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
            if (net.Slot(slot).used) {
                mask |= (uint8_t) (1u << slot);
            }
        }
    }
    return mask;
}

uint8_t BattleResultCharacter(NetSession& net, uint8_t slot) {
    if (slot >= kMaxPlayers) {
        return 0;
    }
    const int8_t captured = net.BattleResultCharacter(slot);
    if (captured >= 0 && captured < (int) kNumCharacters) {
        return (uint8_t) captured;
    }
    // A human roster entry remains authoritative after the race scene resets.
    if (net.Slot(slot).used && net.Slot(slot).character < kNumCharacters) {
        return net.Slot(slot).character;
    }

    // CPU fillers do not have a roster entry. Reproduce OnRaceStart's frozen
    // spare-character walk so their portrait survives the scene teardown too.
    const uint8_t startMask = BattleStartMask(net);
    uint32_t claimed = 0;
    for (uint8_t row = 0; row < kMaxPlayers; row++) {
        if ((startMask & (uint8_t) (1u << row)) != 0) {
            claimed |= 1u << (net.Slot(row).character & (kNumCharacters - 1));
        }
    }
    uint8_t spare = 0;
    for (uint8_t row = 0; row <= slot; row++) {
        if ((startMask & (uint8_t) (1u << row)) != 0) {
            continue;
        }
        while (spare < kNumCharacters && (claimed & (1u << spare)) != 0) {
            spare++;
        }
        const uint8_t character = spare < kNumCharacters ? spare : (uint8_t) (row % kNumCharacters);
        claimed |= 1u << character;
        if (row == slot) {
            return character;
        }
    }
    if ((startMask & (uint8_t) (1u << slot)) != 0 && net.Slot(slot).character < kNumCharacters) {
        return net.Slot(slot).character;
    }
    const int pid = net.LocalSlot() < kMaxPlayers ? NetPuppet::SlotToPlayerId(slot, net.LocalSlot()) : -1;
    if (pid >= 0 && pid < NUM_PLAYERS) {
        const int character = gPlayers[pid].characterId;
        if (character >= 0 && character < (int) kNumCharacters) {
            return (uint8_t) character;
        }
    }
    return 0;
}

int BattleResultRows(NetSession& net, BattleResultRow (&rows)[kMaxPlayers]) {
    if (net.GpHolding()) {
        // Host and clients render the same archived result, including late-join
        // replays. Never index playerHUD here: it only has four entries and
        // remote/puppet karts are not represented there.
        const ResultPayload* result = net.GpCurrentResult();
        if (result == nullptr) {
            return 0;
        }
        int count = 0;
        for (uint8_t place = 0; place < kMaxPlayers; place++) {
            const uint8_t character = result->charOrder[place];
            if (character >= kNumCharacters) {
                continue;
            }
            BattleResultRow& row = rows[count++];
            row.slot = kNoSlot;
            row.character = character;
            row.rank = place + 1;
            row.winner = place == 0;
            row.points = net.GpPointsForPlace(place);
            if (result->hasBattleStats) {
                row.hits = result->hitsByChar[character];
                row.balloonsRemaining = result->balloonsByChar[character];
                row.aliveCentiseconds = result->aliveCentisecondsByChar[character];
            } else {
                if (result->totalTimeCs[character] != 0) {
                    GpFormatTime(result->totalTimeCs[character], row.totalTime, sizeof(row.totalTime));
                }
                for (uint8_t lap = 0; lap < 3; lap++) {
                    if (result->lapTimeCs[character][lap] != 0) {
                        GpFormatTime(result->lapTimeCs[character][lap], row.lapTimes[lap],
                                     sizeof(row.lapTimes[lap]));
                    }
                }
            }
            const char* driver = DriverForChar(net, character);
            if (driver != nullptr) {
                snprintf(row.name, sizeof(row.name), "%s", driver);
            } else {
                snprintf(row.name, sizeof(row.name), "CPU %s", kCharacterNames[character]);
            }
        }
        return count;
    }
    const uint8_t participants = net.BattleParticipantMask();
    BattleOverPayload result{};
    result.winnerSlot = net.BattleWinnerSlot();
    result.elimCount = net.BattleElimCount();
    for (uint8_t i = 0; i < result.elimCount; i++) {
        result.elimSlots[i] = net.BattleElimSlot(i);
    }
    result.orderCount = net.BattleOrderCount();
    for (uint8_t i = 0; i < result.orderCount; i++) {
        result.orderSlots[i] = net.BattleOrderSlot(i);
    }
    uint8_t order[kMaxPlayers];
    const uint8_t count = BattleResultOrder(result, participants, order);
    for (uint8_t i = 0; i < count; i++) {
        const uint8_t slot = order[i];
        rows[i].slot = slot;
        rows[i].character = BattleResultCharacter(net, slot);
        rows[i].rank = (uint8_t) (i + 1);
        rows[i].winner = slot == net.BattleWinnerSlot();
        rows[i].hits = net.BattleHitCount(slot);
        rows[i].balloonsRemaining = net.BattleBalloonsRemaining(slot);
        rows[i].aliveCentiseconds = net.BattleAliveCentiseconds(slot);
        const NetSlot& roster = net.Slot(slot);
        if (roster.used) {
            const char* name = roster.name[0] != 0 ? roster.name : "Player";
            strncpy(rows[i].name, name, kMaxNameLen - 1);
            rows[i].name[kMaxNameLen - 1] = 0;
        } else {
            snprintf(rows[i].name, sizeof(rows[i].name), "CPU %s", kCharacterNames[rows[i].character]);
        }
    }
    return count;
}

ImTextureID BattleResultFace(const BattleResultRow& row) {
    if (row.character >= kNumCharacters) {
        return nullptr;
    }
    // The stock result loader maps character id -> animation table index via
    // D_800EFD64. Use the actual animation texture rather than a new asset.
    const int animationIndex = D_800EFD64[row.character];
    MkAnimation* animation = row.winner ? gCharacterCelebrateAnimation[animationIndex]
                                       : gCharacterDefeatAnimation[animationIndex];
    // Celebration animations finish on a held happy frame. The N64 result
    // sequence shows the settled winner expression, not the first blink frame.
    int frameIndex = 0;
    if (row.winner) {
        while (animation[frameIndex + 1].mk64Texture != nullptr) {
            frameIndex++;
        }
    }
    MenuTexture* frame = animation[frameIndex].mk64Texture;
    if (frame == nullptr || frame->textureData == nullptr) {
        return nullptr;
    }
    auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
    auto fast3dGui = std::dynamic_pointer_cast<Fast::Fast3dGui>(gui);
    if (fast3dGui == nullptr) {
        return nullptr;
    }
    const char* resource = reinterpret_cast<const char*>(frame->textureData);
    const std::string cacheName = std::string("net-battle-face:") + resource;
    if (!fast3dGui->HasTextureByName(cacheName)) {
        fast3dGui->LoadGuiTexture(cacheName, resource);
    }
    return fast3dGui->GetTextureByName(cacheName);
}

void DrawBattleBoard(NetSession& net) {
    static bool sDismissed = false;
    static bool sLoggedOnce = false;
    static uint32_t sGpRace = kNoSlot;
    const bool gpIntermission = net.GpHolding();
    if (!gpIntermission) {
        sGpRace = kNoSlot;
    } else if (sGpRace != net.GpRaceIndex()) {
        sGpRace = net.GpRaceIndex();
        sDismissed = false;
        sLoggedOnce = false;
    }
    if (net.GetRole() == Role::Offline || (!net.BattleResultValid() && !gpIntermission) ||
        (!net.IsBattleMode() && !gpIntermission)) {
        sDismissed = false;
        sLoggedOnce = false;
        return;
    }
    // Bugfix round 5 reserves the lead and banner windows for the existing
    // "Playername WINS" ceremony. Show the portrait standings in the following
    // hold, including while the race scene is still active, then keep the board
    // available in the lobby until dismissed or the next Battle starts.
    const uint64_t resultMs = gpIntermission ? net.GpResultMs() : net.BattleResultMs();
    const uint64_t elapsedMs = resultMs != 0 && SteadyMs() >= resultMs ? SteadyMs() - resultMs : 0;
    if (gpIntermission) {
        // The result stays visible until the player closes it or the host starts
        // the next race. Its duration is controlled by GpResultSeconds().
        if (sDismissed) {
            return;
        }
    } else if (elapsedMs < kBattleWinLeadMs + kBattleWinShowMs || sDismissed) {
        return;
    }

    BattleResultRow rows[kMaxPlayers];
    const int rowCount = BattleResultRows(net, rows);
    if (rowCount <= 0) {
        return; // no result participants: do not divide by zero in the grid layout
    }
    if (!sLoggedOnce) {
        sLoggedOnce = true;
        if (NetBattleDebugEnabled()) {
            char line[192];
            snprintf(line, sizeof(line), "battle portrait board open role=%d winnerSlot=%d rows=%d",
                     (int) net.GetRole(), (int) net.BattleWinnerSlot(), rowCount);
            NetBattleLog(line);
        }
    }

    ImFont* font = ImGui::GetFont();
    const float win = WindowScale();
    const float fs = ImGui::GetFontSize() * win * 0.85f;
    const float scale = (font != nullptr && font->FontSize > 0.0f ? font->FontSize / 18.0f : 1.0f) * win;
    const float lineH = LineH(font, fs);
    const bool showNextTrackCountdown = gpIntermission && net.GpRaceIndex() + 1 < net.GpNumRaces();
    const float countdownFs = fs * 0.8f;
    const float countdownLineH = LineH(font, countdownFs);
    // Small grids get two wider columns so the stacked statistics can use a
    // larger font. Larger grids stay within two rows.
    const int columns = std::min(rowCount, rowCount <= 4 ? 2 : kBattleResultColumns);
    const int gridRows = (rowCount + columns - 1) / columns;
    const ImVec2 vp = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    const float marginX = std::max(12.0f * scale, vs.x * 0.04f);
    const float marginY = std::max(12.0f * scale, vs.y * 0.04f);
    const float blockW = std::max(1.0f, std::min(vs.x - 2.0f * marginX, 1100.0f));
    const float blockH = std::max(1.0f, vs.y - 2.0f * marginY);
    const ImVec2 top(vp.x + (vs.x - blockW) * 0.5f, vp.y + (vs.y - blockH) * 0.5f);
    const float px = 16.0f * scale;
    const float py = 12.0f * scale;
    const float cardGap = 10.0f * scale;
    const float headerH = lineH + (showNextTrackCountdown ? countdownLineH + 2.0f * scale : 0.0f) +
                          2.0f * cardGap;
    const float availableW = std::max(1.0f, blockW - 2.0f * px - (columns - 1) * cardGap);
    const float availableH = std::max(1.0f, blockH - 2.0f * py - headerH - (gridRows - 1) * cardGap);
    const float cardW = availableW / columns;
    const float cardH = availableH / gridRows;
    const int statLines = gpIntermission ? (net.IsBattleMode() ? 4 : 5) : 3;
    float statsFs = fs;
    const float statsWidthCap = std::max(1.0f, cardW - 8.0f * scale);
    const float longestStat = std::max(TextW(font, statsFs, "Total 123:45.67"),
                                       TextW(font, statsFs, "Alive 123:45"));
    if (longestStat > statsWidthCap) {
        statsFs *= statsWidthCap / longestStat;
    }
    const float minFace = std::min(cardW, 64.0f * scale);
    const float availableStatsH = std::max(1.0f, cardH - minFace - lineH - 20.0f * scale);
    const float naturalStatsH = statLines * LineH(font, statsFs);
    if (naturalStatsH > availableStatsH) {
        statsFs *= availableStatsH / naturalStatsH;
    }
    const float statsLineH = LineH(font, statsFs);
    const float textReserve = lineH + statsLineH * statLines + 20.0f * scale;
    const float faceSize = std::min(cardW, std::max(1.0f, cardH - textReserve));
    const float rankFs = std::min(fs * 2.0f, std::max(fs * 1.5f, faceSize * 0.45f));
    const float rankLineH = LineH(font, rankFs);

    ImDrawList* fg = ImGui::GetForegroundDrawList();
    fg->AddRectFilled(top, ImVec2(top.x + blockW, top.y + blockH),
                      ImGui::GetColorU32(ImVec4(0.03f, 0.03f, 0.05f, 0.94f)), 10.0f * scale);
    fg->AddRect(top, ImVec2(top.x + blockW, top.y + blockH), ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 0.65f)),
                10.0f * scale, 0, 1.5f * scale);
    fg->AddText(font, fs, ImVec2(top.x + px, top.y + py), ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 1.0f)),
                gpIntermission ? "TRACK RESULTS" : "BATTLE RANKING");
    if (showNextTrackCountdown) {
        const int seconds = (int) ((net.GpNextRaceRemainingMs() + 999) / 1000);
        char countdown[64];
        snprintf(countdown, sizeof(countdown), "NEXT TRACK IN %d", seconds);
        fg->AddText(font, countdownFs, ImVec2(top.x + px, top.y + py + lineH + 2.0f * scale),
                    ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 1.0f)), countdown);
    }
    {
        const std::string closeLabel = ScoreScreenCloseLabel();
        const ImVec2 dismissSize(TextW(font, fs * 0.65f, closeLabel.c_str()), fs * 0.65f);
        const ImVec2 dismissPos(top.x + blockW - px - dismissSize.x, top.y + py);
        const bool closePressed = ScoreScreenClosePressed() || (ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            ImGui::IsMouseHoveringRect(dismissPos, ImVec2(dismissPos.x + dismissSize.x + 8.0f * scale,
                                                          dismissPos.y + dismissSize.y + 4.0f * scale)));
        fg->AddRectFilled(dismissPos, ImVec2(dismissPos.x + dismissSize.x + 8.0f * scale,
                                             dismissPos.y + dismissSize.y + 4.0f * scale),
                          ImGui::GetColorU32(ImVec4(0.2f, 0.2f, 0.24f, 1.0f)), 3.0f * scale);
        fg->AddText(font, fs * 0.65f, dismissPos, ImGui::GetColorU32(ImVec4(1.0f, 1.0f, 1.0f, 1.0f)),
                    closeLabel.c_str());
        if (closePressed) {
            sDismissed = true;
            return;
        }
    }

    const float gridX = top.x + px;
    const float gridY = top.y + py + headerH;
    for (int i = 0; i < rowCount; ++i) {
        const BattleResultRow& row = rows[i];
        const int column = i % columns;
        const int resultRow = i / columns;
        const ImVec2 cardPos(gridX + column * (cardW + cardGap), gridY + resultRow * (cardH + cardGap));
        const ImVec2 facePos(cardPos.x, cardPos.y);
        fg->AddRectFilled(ImVec2(cardPos.x, cardPos.y), ImVec2(cardPos.x + cardW, cardPos.y + cardH),
                          ImGui::GetColorU32(ImVec4(0.08f, 0.08f, 0.11f, 1.0f)), 4.0f * scale);
        fg->AddRectFilled(facePos, ImVec2(facePos.x + faceSize, facePos.y + faceSize),
                          ImGui::GetColorU32(CharacterColor(row.character)), 2.0f * scale);
        if (ImTextureID face = BattleResultFace(row)) {
            fg->AddImage(face, ImVec2(facePos.x + 2.0f * scale, facePos.y + 2.0f * scale),
                         ImVec2(facePos.x + faceSize - 2.0f * scale, facePos.y + faceSize - 2.0f * scale));
        }
        char rank[16];
        snprintf(rank, sizeof(rank), "%u", (unsigned) row.rank);
        const ImVec4 rankColor = row.rank == 1 ? ImVec4(1.0f, 0.82f, 0.20f, 1.0f)
                                 : row.rank == 2 ? ImVec4(0.80f, 0.86f, 0.95f, 1.0f)
                                 : row.rank == 3 ? ImVec4(0.95f, 0.55f, 0.25f, 1.0f)
                                                 : ImVec4(1.0f, 0.95f, 0.75f, 1.0f);
        const ImVec2 rankPos(cardPos.x + 3.0f * scale,
                             cardPos.y + std::max(2.0f * scale, faceSize - rankLineH));
        const float outline = std::max(1.0f, 2.0f * scale);
        const ImU32 outlineColor = ImGui::GetColorU32(ImVec4(0.02f, 0.02f, 0.04f, 1.0f));
        for (int oy = -1; oy <= 1; ++oy) {
            for (int ox = -1; ox <= 1; ++ox) {
                if (ox != 0 || oy != 0) {
                    fg->AddText(font, rankFs, ImVec2(rankPos.x + ox * outline, rankPos.y + oy * outline),
                                outlineColor, rank);
                }
            }
        }
        fg->AddText(font, rankFs, rankPos, ImGui::GetColorU32(rankColor), rank);
        fg->AddText(font, fs * 0.75f, ImVec2(cardPos.x, cardPos.y + faceSize + 4.0f * scale),
                    ImGui::GetColorU32(CharacterColor(row.character)), row.name);
        float statsY = cardPos.y + faceSize + lineH + 4.0f * scale;
        const ImU32 statsColor = ImGui::GetColorU32(ImVec4(0.90f, 0.90f, 0.94f, 1.0f));
        auto drawStat = [&](const char* text) {
            fg->AddText(font, statsFs, ImVec2(cardPos.x, statsY), statsColor, text);
            statsY += statsLineH;
        };
        char stat[64];
        if (gpIntermission && net.IsBattleMode()) {
            const uint32_t aliveSeconds = row.aliveCentiseconds / 100;
            snprintf(stat, sizeof(stat), "+%u pts", (unsigned) row.points);
            drawStat(stat);
            snprintf(stat, sizeof(stat), "%u hits", (unsigned) row.hits);
            drawStat(stat);
            snprintf(stat, sizeof(stat), "%d balloons", (int) row.balloonsRemaining);
            drawStat(stat);
            snprintf(stat, sizeof(stat), "Alive %u:%02u", (unsigned) (aliveSeconds / 60),
                     (unsigned) (aliveSeconds % 60));
            drawStat(stat);
        } else if (gpIntermission) {
            snprintf(stat, sizeof(stat), "+%u pts", (unsigned) row.points);
            drawStat(stat);
            snprintf(stat, sizeof(stat), "Total %s", row.totalTime[0] != 0 ? row.totalTime : "--:--.--");
            drawStat(stat);
            for (uint8_t lap = 0; lap < 3; lap++) {
                snprintf(stat, sizeof(stat), "Lap %u %s", (unsigned) lap + 1,
                         row.lapTimes[lap][0] != 0 ? row.lapTimes[lap] : "--:--.--");
                drawStat(stat);
            }
        } else {
            const uint32_t aliveSeconds = row.aliveCentiseconds / 100;
            snprintf(stat, sizeof(stat), "%d balloons", (int) row.balloonsRemaining);
            drawStat(stat);
            snprintf(stat, sizeof(stat), "%u hits", (unsigned) row.hits);
            drawStat(stat);
            snprintf(stat, sizeof(stat), "Alive %u:%02u", (unsigned) (aliveSeconds / 60),
                     (unsigned) (aliveSeconds % 60));
            drawStat(stat);
        }
    }
}

// One row of the Battle balloon board. Mirrors RankRow's ownership rules so
// the board names the PLAYER (human name, or "CPU" for a filler) exactly like
// the Versus rank list instead of only the character.
enum BattleRowStatus {
    kBattleAlive = 0, // balloons >= 0
    kBattleBomb = 1,  // player has turned into the active ghost bomb
    kBattleGhost = 2, // detonated ghost, still roaming
    kBattleDead = 3,  // ghost detonated, the kart vanished (PLAYER_EXISTS cleared)
};
struct BattleRow {
    int pid;
    uint8_t slot;
    bool human;
    uint8_t character;
    int16_t balloons;
    uint8_t hits;
    uint8_t status; // BattleRowStatus
    char name[kMaxNameLen];
};
// Bugfix round 5: an eliminated kart's PLAYER_EXISTS bit is cleared when its
// ghost bomb detonates (func_8008FC1C; DrainBattleGhost mirrors it on peers),
// which used to drop its row from the Battle board. Remember every participant
// of the current Battle by StartSeq so the row survives, labelled GHOST while
// eliminated-but-present and DEAD once vanished.
struct BattleParticipants {
    uint32_t seq = 0; // StartSeq this record belongs to
    uint32_t spawnSeq = 0; // grid spawn that produced these participants
    bool seen[kMaxPlayers] = {};
    uint8_t character[kMaxPlayers] = {};
    uint8_t slot[kMaxPlayers] = {};
    bool human[kMaxPlayers] = {};
    char name[kMaxPlayers][kMaxNameLen] = {};
};
BattleParticipants sBattlePart;

// v25 net Battle live HUD: replaces the race rank list (no ranks in a Battle)
// with a balloon board styled like the Versus ranking list: a rounded badge
// (balloon count, or OUT), the character in its identity color (Mario red,
// Luigi green, ...), and the human player's name or "CPU" in the right column -
// the same colors and layout CollectRows/NetOverlayWindow::Draw use. Every
// machine already mirrors peer balloon counts (netplay task 9), so both screens
// show the same table. Rows are sorted live-health-first (more balloons above),
// so the gold badge marks the kart in the lead.
void DrawBattleLiveBox(NetSession& net, float win) {
    BattleRow rows[kMaxPlayers];
    int rowCount = 0;
    const uint8_t localSlot = net.LocalSlot();
    const uint32_t puppetMask = NetPuppet::Instance().PuppetMask();
    // StartSeq changes while the previous grid is still loaded. Do not bind that
    // old field to the new race: wait until setup_race() spawns a new grid.
    const uint32_t spawnSeq = NetplayGridSpawnSeq();
    if (sBattlePart.seq != net.StartSeq()) {
        sBattlePart = BattleParticipants{};
        sBattlePart.seq = net.StartSeq();
        sBattlePart.spawnSeq = spawnSeq;
    } else if (sBattlePart.spawnSeq != spawnSeq) {
        sBattlePart = BattleParticipants{};
        sBattlePart.seq = net.StartSeq();
        sBattlePart.spawnSeq = spawnSeq;
    }
    for (int pid = 0; pid < NUM_PLAYERS; pid++) {
        const Player& pl = gPlayers[pid];
        const bool existsNow = (pl.type & PLAYER_EXISTS) != 0;
        // First sighting of this kart in this Battle: remember who it is so the
        // row can outlive the PLAYER_EXISTS clear when the ghost detonates.
        const bool firstSighting = existsNow && !sBattlePart.seen[pid];
        if (firstSighting) {
            // Same ownership rule as CollectRows: puppethood is about WHO
            // replicates the kart, ownership comes from the roster slot's used bit.
            const bool puppet = (puppetMask >> pid) & 1u;
            const bool humanHere = pid == 0;
            const uint8_t slot = humanHere ? localSlot : (uint8_t) (pid <= localSlot ? pid - 1 : pid);
            sBattlePart.seen[pid] = true;
            sBattlePart.character[pid] = (uint8_t) (pl.characterId & (kNumCharacters - 1));
            sBattlePart.slot[pid] = slot;
            const char* nm = net.Slot(slot).name;
            if ((puppet || humanHere) && net.Slot(slot).used && nm != nullptr && nm[0] != 0) {
                sBattlePart.human[pid] = true;
                snprintf(sBattlePart.name[pid], kMaxNameLen, "%.10s", nm);
            } else {
                sBattlePart.human[pid] = false;
                sBattlePart.name[pid][0] = 0;
            }
        }
        if (!sBattlePart.seen[pid]) {
            continue; // not part of this Battle (empty grid tile or fresh battle)
        }
        BattleRow& row = rows[rowCount++];
        row.pid = pid;
        const NetSlot& roster = net.Slot(sBattlePart.slot[pid]);
        row.character = roster.used && roster.character < kNumCharacters
                            ? roster.character
                            : sBattlePart.character[pid];
        if (NetBattleDebugEnabled() && firstSighting) {
            char line[224];
            snprintf(line, sizeof(line), "LiveRow pid=%d slot=%d rosterUsed=%d rosterCharacter=%d engineCharacter=%d rowCharacter=%d raceState=%d startSeq=%u spawnSeq=%u",
                     pid, sBattlePart.slot[pid], roster.used ? 1 : 0, roster.character, pl.characterId, row.character,
                     (int) gRaceState, (unsigned) net.StartSeq(), (unsigned) NetplayGridSpawnSeq());
            NetBattleLog(line);
        }
        row.slot = sBattlePart.slot[pid];
        row.human = sBattlePart.human[pid];
        memcpy(row.name, sBattlePart.name[pid], kMaxNameLen);
        row.balloons = gPlayerBalloonCount[pid];
        row.hits = net.BattleHitCount(row.slot); // v26 Battle hit feed: hits LANDED
        // Bug 24: distinguish the player's first transformation into an active
        // BOMB from a detonated ghost. The old code labelled every eliminated
        // kart GHOST, so the requested initial BOMB state was never represented.
        const bool detonated = row.balloons < 0 && (pl.type & PLAYER_INVISIBLE_OR_BOMB) != 0 &&
                               (pl.type & PLAYER_UNKNOWN_0x40) == 0;
        if (!existsNow || detonated) {
            row.status = (uint8_t) kBattleDead;
        } else if (row.balloons < 0 && (pl.type & PLAYER_UNKNOWN_0x40) != 0) {
            row.status = (uint8_t) kBattleBomb;
        } else if (row.balloons < 0) {
            row.status = (uint8_t) kBattleGhost;
        } else {
            row.status = (uint8_t) kBattleAlive;
        }
    }
    // Standings order: alive karts above eliminated ones, more balloons first
    // (same descending feel as the rank list), ghosts above dead, stable by
    // playerId on ties.
    std::sort(rows, rows + rowCount, [](const BattleRow& a, const BattleRow& b) {
        if (a.status != b.status) {
            return a.status < b.status; // alive (0) < ghost (1) < dead (2)
        }
        if (a.status == (uint8_t) kBattleAlive && a.balloons != b.balloons) {
            return a.balloons > b.balloons;
        }
        return a.pid < b.pid;
    });

    ImFont* font = ImGui::GetFont();
    win *= 0.75f;
    const float fs = ImGui::GetFontSize() * win;
    const float scale = (font != nullptr && font->FontSize > 0.0f ? font->FontSize / 18.0f : 1.0f) * win;
    const float lineH = LineH(font, fs);
    const float rowH = lineH * 1.85f;
    const float rowGap = 4.0f * scale;
    const float pad = 10.0f * scale;
    const float colGap = 12.0f * scale;
    // Badge must fit all state labels, including the initial BOMB transformation.
    const float elimW = std::max(TextW(font, fs, "GHOST"),
                                 std::max(TextW(font, fs, "BOMB"), TextW(font, fs, "DEAD"))) + 6.0f * scale;
    const float badge = std::max(rowH * 1.1f, elimW);
    const float badgeColW = std::max(badge, TextW(font, fs, "Balloons"));

    float charColW = 0.0f;
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        charColW = std::max(charColW, TextW(font, fs, kCharacterNames[c]));
    }
    float nameColW = TextW(font, fs, "CPU");
    for (int i = 0; i < rowCount; i++) {
        if (rows[i].human) {
            // Rows already contain the 10-character display cap; measure that
            // exact text so the name column and Hits column stay aligned.
            nameColW = std::max(nameColW, TextW(font, fs, rows[i].name));
        }
    }
    // Match the ranking window: include occupied roster names even before their
    // karts appear, using the same 10-character display limit.
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        const NetSlot& roster = net.Slot(slot);
        if (!roster.used || roster.name[0] == '\0') {
            continue;
        }
        char displayName[kMaxNameLen];
        snprintf(displayName, sizeof(displayName), "%.10s", roster.name);
        nameColW = std::max(nameColW, TextW(font, fs, displayName));
    }
    const float hitsColW = std::max(TextW(font, fs, "Hits"), TextW(font, fs, "999"));
    const float pointsColW = TextW(font, fs, "999 pts");
    char header[48];
    snprintf(header, sizeof(header), "BATTLE");
    const float headerW = TextW(font, fs, header);

    const bool showPoints = net.GpActive();
    const float contentW = badgeColW + colGap + charColW + colGap + nameColW + colGap + hitsColW + colGap + pointsColW;
    const float panelW = contentW + 2.0f * pad;
    const float headerPanelW = headerW + ImGui::GetStyle().WindowPadding.x * 2.0f + 2.0f * pad;
    const float defaultPanelW = std::max(panelW, headerPanelW);
    const float defaultPanelH = (lineH + ImGui::GetStyle().ItemSpacing.y) * 2.0f + ImGui::GetStyle().ItemSpacing.y +
                                6.0f * scale + (float) kMaxPlayers * (rowH + rowGap) + 2.0f * pad;
    const ImVec2 viewportSize = ImGui::GetMainViewport()->WorkSize;
    const float minPanelW = std::min(120.0f * scale, viewportSize.x);
    const float minPanelH = 1.0f;

    // Match the ranking window: default to the full field/points height, top-left,
    // and allow both mouse resizing directions without restoring old saved sizes.
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetMainViewport()->WorkPos.x + 12.0f * scale,
                                   ImGui::GetMainViewport()->WorkPos.y + 12.0f * scale),
                            ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(defaultPanelW, defaultPanelH), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(minPanelW, minPanelH), viewportSize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(colGap, rowGap));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.04f, 0.06f, 0.72f));
    if (ImGui::Begin("Battle", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float left = ImGui::GetCursorScreenPos().x;
        DrawScaledText(dl, font, fs, header, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        ImGui::Dummy(ImVec2(0.0f, lineH));
        // Column captions (muted, like the rank list's "Players" line).
        const float capY = ImGui::GetCursorScreenPos().y;
        dl->AddText(font, fs, ImVec2(left, capY),
                    ImGui::GetColorU32(ImVec4(0.78f, 0.80f, 0.86f, 1.0f)), "Balloons");
        dl->AddText(font, fs, ImVec2(left + badgeColW + colGap + charColW + colGap + nameColW + colGap, capY),
                    ImGui::GetColorU32(ImVec4(0.78f, 0.80f, 0.86f, 1.0f)), "Hits");
        dl->AddText(font, fs, ImVec2(left + badgeColW + colGap + charColW + colGap + nameColW + colGap + hitsColW +
                                         colGap,
                                     capY),
                    ImGui::GetColorU32(ImVec4(0.78f, 0.80f, 0.86f, 1.0f)), "Points");
        ImGui::Dummy(ImVec2(0.0f, lineH));
        for (int i = 0; i < rowCount; i++) {
            const BattleRow& row = rows[i];
            const ImVec2 rowMin = ImGui::GetCursorScreenPos();

            // Row band for this machine's own kart so you can find yourself.
            if (row.pid == 0) {
                dl->AddRectFilled(rowMin, ImVec2(rowMin.x + ImGui::GetWindowSize().x - 2.0f * pad, rowMin.y + rowH),
                                  ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 0.16f)), 4.0f * scale);
            }

            // Balloon badge: rounded square, live count, BOMB (active ghost bomb),
            // GHOST (detonated roaming ghost), or DEAD (detonated, kart vanished).
            // Gold marks the kart in the lead (alive with the most balloons),
            // violet marks a ghost, dark red a dead kart, dark blue-grey a live.
            const bool leading = i == 0 && row.status == (uint8_t) kBattleAlive;
            const ImU32 badgeBg = ImGui::GetColorU32(
                leading ? ImVec4(1.0f, 0.78f, 0.15f, 1.0f)
                        : (row.status == (uint8_t) kBattleDead
                               ? ImVec4(0.38f, 0.16f, 0.16f, 1.0f)
                               : (row.status == (uint8_t) kBattleGhost ? ImVec4(0.30f, 0.24f, 0.48f, 1.0f)
                                                                      : ImVec4(0.22f, 0.24f, 0.32f, 1.0f))));
            const ImU32 badgeFg = ImGui::GetColorU32(
                leading ? ImVec4(0.08f, 0.06f, 0.0f, 1.0f) : ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            const ImVec2 badgeMin = rowMin;
            const ImVec2 badgeMax = ImVec2(rowMin.x + badge, rowMin.y + rowH);
            dl->AddRectFilled(badgeMin, badgeMax, badgeBg, 4.0f * scale);
            char badgeText[8];
            if (row.status == (uint8_t) kBattleDead) {
                snprintf(badgeText, sizeof(badgeText), "DEAD");
            } else if (row.status == (uint8_t) kBattleBomb) {
                snprintf(badgeText, sizeof(badgeText), "BOMB");
            } else if (row.status == (uint8_t) kBattleGhost) {
                snprintf(badgeText, sizeof(badgeText), "GHOST");
            } else {
                // count is the highest present index (0..2); live balloons = +1.
                snprintf(badgeText, sizeof(badgeText), "%d", (int) row.balloons + 1);
            }
            const ImVec2 badgeSize(TextW(font, fs, badgeText), lineH);
            dl->AddText(font, fs,
                        ImVec2(badgeMin.x + (badge - badgeSize.x) * 0.5f, badgeMin.y + (rowH - badgeSize.y) * 0.5f),
                        badgeFg, badgeText);

            // Column 2: character in its identity color (Mario red, Luigi green,
            // ...). Column 3: the human player's name (light blue), or "CPU"
            // (grey) for a filler - exactly the Versus rank list's columns.
            const ImU32 charCol = ImGui::GetColorU32(CharacterColor(row.character));
            const float charX = left + badgeColW + colGap;
            const ImU32 nameCol = ImGui::GetColorU32(row.human ? ImVec4(0.72f, 0.92f, 1.0f, 1.0f)
                                                               : ImVec4(0.55f, 0.56f, 0.60f, 1.0f));
            const float nameX = charX + charColW + colGap;
            const float textY = rowMin.y + (rowH - lineH) * 0.5f;
            dl->AddText(font, fs, ImVec2(charX, textY), charCol, kCharacterNames[row.character]);
            dl->AddText(font, fs, ImVec2(nameX, textY), nameCol, row.human ? row.name : "CPU");
            // Column 4: hits LANDED this match (v26 hit feed), muted gold when
            // > 0, grey at 0. The feed is always on.
            const float hitsX = nameX + nameColW + colGap;
            char hitsText[8];
            snprintf(hitsText, sizeof(hitsText), "%d", (int) row.hits);
            dl->AddText(font, fs, ImVec2(hitsX, textY),
                        ImGui::GetColorU32(row.hits > 0 ? ImVec4(1.0f, 0.85f, 0.35f, 1.0f)
                                                        : ImVec4(0.55f, 0.56f, 0.60f, 1.0f)),
                        hitsText);
            const float pointsX = hitsX + hitsColW + colGap;
            char pointsText[24];
            snprintf(pointsText, sizeof(pointsText), "%u pts", (unsigned) net.GpPointsByChar(row.character));
            dl->AddText(font, fs, ImVec2(pointsX, textY),
                        ImGui::GetColorU32(ImVec4(0.82f, 0.86f, 0.92f, 1.0f)), pointsText);

            // Advance the cursor a full row; all content was absolute-drawn.
            ImGui::Dummy(ImVec2(ImGui::GetWindowSize().x - 2.0f * pad, rowH));
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

// Championship totals, one row per CHARACTER, drawn inside the top-left box:
// "Luigi 14" means the kart's points, whoever is driving it right now. All text
// in the panel is drawn through the font API at fs, so width measurement has to
// use the same pair (see WindowScale).
float ChampionshipWidth(NetSession& net, const uint8_t (&order)[kNumCharacters], uint8_t n, ImFont* font, float fs) {
    if (n == 0) {
        return 0.0f;
    }
    char head[48];
    snprintf(head, sizeof(head), "Points  race %d/%d", (int) net.GpRaceIndex() + 1, (int) net.GpNumRaces());
    float w = TextW(font, fs, head);
    for (uint8_t i = 0; i < n; i++) {
        char line[40];
        snprintf(line, sizeof(line), "%d. %-8s %u", (int) i + 1, kCharacterNames[order[i]],
                 (unsigned) net.GpPointsByChar(order[i]));
        w = std::max(w, TextW(font, fs, line));
    }
    return w;
}

void DrawChampionshipRows(NetSession& net, const uint8_t (&order)[kNumCharacters], uint8_t n, ImFont* font, float fs) {
    if (n == 0) {
        return;
    }
    ImGui::Separator();
    const float lineH = LineH(font, fs);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    char head[48];
    snprintf(head, sizeof(head), "Points  race %d/%d", (int) net.GpRaceIndex() + 1, (int) net.GpNumRaces());
    DrawScaledText(dl, font, fs, head, ImVec4(0.80f, 0.86f, 0.72f, 1.0f));
    ImGui::Dummy(ImVec2(0.0f, lineH));
    for (uint8_t i = 0; i < n; i++) {
        const uint8_t c = order[i];
        char line[40];
        snprintf(line, sizeof(line), "%d. %-8s %u", (int) i + 1, kCharacterNames[c],
                 (unsigned) net.GpPointsByChar(c));
        DrawScaledText(dl, font, fs, line, CharacterColor(c));
        ImGui::Dummy(ImVec2(0.0f, lineH));
    }
}

// Karts that have already crossed the line go at the bottom of the left box:
// place, character, race time and the points that place is worth. Arrival order IS
// the finishing order, so those rows are final the moment they appear - the
// closing timer only decides the places of the karts still out there. Times ride
// in on GpFinish packets from the host's race clock, so both screens print the
// same numbers. Width first, because the panel is sized before it is begun.
float FinishBoardWidth(NetSession& net, float scale, float colGap, ImFont* font, float fs) {
    const uint8_t n = net.GpFinishCount();
    if (n == 0) {
        return 0.0f;
    }
    float w = TextW(font, fs, "Finished");
    for (uint8_t i = 0; i < n; i++) {
        char t[16];
        GpFormatTime(net.GpFinishTimeCs(i), t, sizeof(t));
        const float row = 22.0f * scale + TextW(font, fs, kCharacterNames[net.GpFinishChar(i)]) + colGap +
                          TextW(font, fs, t) + colGap + TextW(font, fs, "+00 pts");
        w = std::max(w, row);
    }
    return w;
}

// Draws those rows inside an already-open window. Each line is built with
// snprintf rather than ImGui::Text's formatter so the column padding is plain C.
void DrawFinishRows(NetSession& net, ImFont* font, float fs) {
    const uint8_t n = net.GpFinishCount();
    if (n == 0) {
        return;
    }
    ImGui::Separator();
    const float lineH = LineH(font, fs);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    char head[24];
    snprintf(head, sizeof(head), "Finished %d", (int) n);
    DrawScaledText(dl, font, fs, head, ImVec4(0.78f, 0.80f, 0.86f, 1.0f));
    ImGui::Dummy(ImVec2(0.0f, lineH));
    for (uint8_t i = 0; i < n; i++) {
        const uint8_t c = net.GpFinishChar(i);
        char t[16];
        GpFormatTime(net.GpFinishTimeCs(i), t, sizeof(t));
        char line[64];
        snprintf(line, sizeof(line), "%d. %-8s %8s  +%u", (int) i + 1,
                 c < kNumCharacters ? kCharacterNames[c] : "?", t, (unsigned) net.GpPointsForPlace(i));
        DrawScaledText(dl, font, fs, line, CharacterColor(c));
        ImGui::Dummy(ImVec2(0.0f, lineH));
    }
}

// Bugfix round 5: big centred "Playername WINS" during the timed Battle win
// ceremony (NetSession holds the exit until wait -> banner -> wait). Drawn on
// the foreground list so it sits over the race scene; the session's battle
// clock drives the window, both machines stage the same sequence.
void DrawBattleWinBanner(NetSession& net) {
    char winnerName[64] = "?";
    if (net.GpHolding()) {
        // The first archived character is the winner of the entry that just ended.
        for (uint8_t character = 0; character < kNumCharacters; character++) {
            if (net.GpRacePlaceOfChar(net.GpRaceIndex(), character) == 0) {
                const char* driver = DriverForChar(net, character);
                snprintf(winnerName, sizeof(winnerName), "%s",
                         driver != nullptr ? driver : kCharacterNames[character]);
                break;
            }
        }
    } else {
        if (!net.IsBattleMode() || !net.BattleWinBannerActive()) {
            return;
        }
        const uint8_t winnerSlot = net.BattleWinnerSlot();
        if (winnerSlot < kMaxPlayers) {
            const NetSlot& s = net.Slot(winnerSlot);
            if (s.used && s.name[0] != 0) {
                snprintf(winnerName, sizeof(winnerName), "%s", s.name); // human player name
            } else {
                // Unclaimed CPU slots have no roster name/character. Use the actual
                // captured result character instead of the slot's default (Mario).
                const uint8_t ch = BattleResultCharacter(net, winnerSlot);
                snprintf(winnerName, sizeof(winnerName), "CPU (%s)", kCharacterNames[ch < kNumCharacters ? ch : 0]);
            }
        }
    }
    char text[96];
    snprintf(text, sizeof(text), "%s WINS", winnerName);
    ImFont* font = ImGui::GetFont();
    const float scale = (font != nullptr && font->FontSize > 0.0f ? font->FontSize / 18.0f : 1.0f) * WindowScale();
    const float size = ImGui::GetFontSize() * 2.4f * WindowScale();
    const ImVec2 sz(TextW(font, size, text), LineH(font, size));
    const ImVec2 vp = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    const float x = vp.x + (vs.x - sz.x) * 0.5f;
    const float y = vp.y + (vs.y - sz.y) * 0.5f;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const float padX = 34.0f * scale;
    const float padY = 18.0f * scale;
    fg->AddRectFilled(ImVec2(x - padX, y - padY), ImVec2(x + sz.x + padX, y + sz.y + padY),
                      ImGui::GetColorU32(ImVec4(0.02f, 0.02f, 0.04f, 0.78f)), 12.0f * scale);
    fg->AddRect(ImVec2(x - padX, y - padY), ImVec2(x + sz.x + padX, y + sz.y + padY),
                ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 0.75f)), 12.0f * scale, 0, 2.0f * scale);
    fg->AddText(font, size, ImVec2(x, y), ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 1.0f)), text);
}

// Big finish-line countdown, dead centre and larger than the rest of the HUD, so
// a driver with their eyes on the track still sees how long is left to improve.
// Drawn on the foreground list: it is session state, not part of the race scene.
float DrawMatchCountdown(const char* label, uint32_t ms, float scale, float y) {
    const int secs = (int) ((ms + 999) / 1000);
    char text[64];
    snprintf(text, sizeof(text), "%s %d", label, secs);
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize() * 1.6f * WindowScale();
    const ImVec2 sz(TextW(font, size, text), LineH(font, size));
    const float cx = ImGui::GetMainViewport()->WorkPos.x + ImGui::GetMainViewport()->WorkSize.x * 0.5f;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const bool urgent = secs <= 10;
    const ImU32 col = ImGui::GetColorU32(urgent ? ImVec4(1.0f, 0.35f, 0.25f, 1.0f) : ImVec4(1.0f, 0.85f, 0.35f, 1.0f));
    const float x = cx - sz.x * 0.5f;
    fg->AddRectFilled(ImVec2(x - 12.0f * scale, y - 6.0f * scale), ImVec2(x + sz.x + 12.0f * scale, y + sz.y + 6.0f * scale),
                      ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.55f)), 6.0f * scale);
    fg->AddText(nullptr, size, ImVec2(x, y), col, text);
    return sz.y + 12.0f * scale;
}

float DrawFinishCountdown(NetSession& net, float scale, float y) {
    return DrawMatchCountdown("FINISH LINE CLOSES IN", net.GpCloseRemainingMs(), scale, y);
}

void CollectRows(NetSession& net, RankRow (&rows)[kMaxPlayers], int& outCount) {
    outCount = 0;
    const uint8_t localSlot = net.LocalSlot();
    const uint32_t puppetMask = NetPuppet::Instance().PuppetMask();
    for (int pid = 0; pid < NUM_PLAYERS; pid++) {
        const Player& pl = gPlayers[pid];
        if (!(pl.type & PLAYER_EXISTS)) {
            continue;
        }
        const bool puppet = (puppetMask >> pid) & 1u;
        const bool humanHere = pid == 0; // this machine's driver is always playerId 0
        const uint8_t slot = humanHere ? localSlot : (uint8_t) (pid <= localSlot ? pid - 1 : pid);
        const NetSlot& roster = net.Slot(slot);
        RankRow& row = rows[outCount++];
        // v11: currentRank is already host-authoritative on a client
        // (NetPuppet::ApplyHostRanks overwrites the engine's local sort with the
        // rank byte that rides in on the State packets), and is the host's own
        // live value on the host. Both machines therefore list the same field
        // in the same order, and the vanilla 1st/2nd HUD badge agrees too.
        row.rank = pl.currentRank;
        row.pid = pid;
        // The roster is authoritative for a human's current selection. Engine
        // character state can be stale after leaving/rehosting or before spawn.
        row.character = roster.used && roster.character < kNumCharacters
                            ? roster.character
                            : (uint8_t) (pl.characterId & (kNumCharacters - 1));
        // Puppethood is about WHO REPLICATES the kart, not who owns the row: a
        // guest also puppet-drives the host's AI filler karts, so inferring
        // "human" from that made every filler read "Player" on a join while the
        // host (which drives its own fillers) correctly read "CPU". Ownership
        // comes from the roster: a row is human only if a player holds its slot.
        const char* nm = roster.name;
        if ((puppet || humanHere) && roster.used && nm != nullptr && nm[0] != 0) {
            row.human = true;
            // Keep the ranking column readable without letting long lobby names
            // widen it or hide rows from the field.
            snprintf(row.name, sizeof(row.name), "%.10s", nm);
        } else {
            row.human = false;
            row.name[0] = 0;
        }
    }
    std::sort(rows, rows + outCount, [](const RankRow& a, const RankRow& b) { return a.rank < b.rank; });
}

uint64_t SteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Shared join/leave + Battle-hit banner stack: top-RIGHT (owner report
// 2026-12-19), right-aligned and scaled with the window like every other HUD
// panel (font drawn through the font API at fs * WindowScale, not ImGui's
// widget-size text). Newest line at the bottom of the stack, fading over the
// last quarter of the line lifetime.
void DrawFeedBanners() {
    const auto& lines = NetFeed::Instance().Lines();
    if (lines.empty()) {
        return;
    }
    ImFont* font = ImGui::GetFont();
    const float win = WindowScale();
    const float fs = ImGui::GetFontSize() * win;
    const float scale = (font != nullptr && font->FontSize > 0.0f ? font->FontSize / 18.0f : 1.0f) * win;
    const float lineH = LineH(font, fs);
    const float px = 14.0f * scale;
    const float py = 7.0f * scale;
    const ImVec2 vp = ImGui::GetMainViewport()->WorkPos;
    const ImVec2 vs = ImGui::GetMainViewport()->WorkSize;
    const float rightEdge = vp.x + vs.x - 16.0f * scale;
    float y = vp.y + 16.0f * scale;
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    const uint64_t now = SteadyMs();
    for (const FeedLine& line : lines) {
        const uint64_t age = now - line.bornMs;
        const uint64_t life = NetFeed::LineLifetimeMs();
        const float fade = age > life * 3 / 4 ? 1.0f - (float) (age - life * 3 / 4) / (float) (life / 4) : 1.0f;
        const float w = TextW(font, fs, line.text.c_str());
        const float x = rightEdge - w;
        fg->AddRectFilled(ImVec2(x - px, y - py), ImVec2(x + w + px, y + lineH + py),
                          ImGui::GetColorU32(ImVec4(0.02f, 0.02f, 0.04f, 0.78f * fade)), 6.0f * scale);
        fg->AddText(font, fs, ImVec2(x, y), ImGui::GetColorU32(ImVec4(1.0f, 0.92f, 0.55f, fade)), line.text.c_str());
        y += lineH + py * 2.0f + 8.0f * scale;
    }
}

} // namespace

void NetOverlayWindow::Draw() {
    NetSession& net = NetSession::Instance();

    // The finale is a GAME event, not an HUD preference: it must show even when
    // the player has toggled the netplay overlay (gMultiplayer.Overlay) off. A
    // host that runs the race with the HUD hidden would otherwise never get its
    // final standings - the one thing this board exists for. Draws nothing
    // unless a net Grand Prix has actually concluded and this machine is on a
    // menu (it gates itself), so leaving it un-gated costs nothing.
    // A lost host is a game event too: the player needs to know even with the
    // netplay HUD off, and especially because the session (and with it the
    // multiplayer window's status line) is already gone by the time this fires.
    DrawDisconnectNotice(net);

    // Same reasoning: a race starting is a game event that must close the
    // settings menu even with the netplay overlay toggled off (owner request:
    // "if the race starts, close the menu"). Latched per armed race, so it runs
    // exactly once and never fights the player reopening the menu mid-race.
    if (net.BattleResultHold()) {
        OpenMultiplayerMenu(net);
    } else {
        sBattleResultMenuOpened = false;
        CloseMenuWhenRaceStarts(net);
    }
    if (net.GetState() == SessionState::Lobby && net.GetRole() == Role::Host && net.IsBattleMode()) {
        OpenMultiplayerMenu(net);
    }

    if (!SessionRacesHere(net)) {
        DrawGrandPrixFinale(net);
    }
    // v25 net Battle result board: same lifecycle as the GP finale (a game
    // event that opens once the match ended and this machine is back on a
    // menu), independent of the overlay visibility toggle.
    DrawBattleBoard(net);
    // Bugfix round 5: big "Playername WINS" during the timed win ceremony.
    DrawBattleWinBanner(net);

    if (SessionRacesHere(net) &&
        (gControllerOne->buttonPressed & (BTN_START | BTN_B)) == (BTN_START | BTN_B)) {
        ToggleVisibility();
    }
    if (!IsVisible()) {
        return;
    }
    NetFeed::Instance().Prune();

    if (!SessionRacesHere(net)) {
        SyncVisibilityConsoleVariable();
        return;
    }

    // v25 net Battle: no race ranks exist in a Battle - the overlay shows the
    // balloon board instead of the rank list (rank suppression, task 12).
    if (net.IsBattleMode()) {
        const float scale = WindowScale();
        DrawBattleLiveBox(net, scale);
        if (net.BattleTimerActive() && net.BattleTimerRemainingMs() <= 60000) {
            DrawMatchCountdown("BATTLE TIME LEFT", net.BattleTimerRemainingMs(), scale,
                               ImGui::GetMainViewport()->WorkPos.y + 96.0f * scale);
        }
        DrawFeedBanners();
        SyncVisibilityConsoleVariable();
        return;
    }

    RankRow rows[kMaxPlayers];
    int rowCount = 0;
    CollectRows(net, rows, rowCount);

    // The ranking HUD has its own scale so it can be smaller than the rest of
    // the overlay without changing unrelated windows.
    ImFont* font = ImGui::GetFont();
    const float win = WindowScale() * 0.75f;
    const float fs = ImGui::GetFontSize() * win;
    const float scale = (font != nullptr && font->FontSize > 0.0f ? font->FontSize / 18.0f : 1.0f) * win;
    const float lineH = LineH(font, fs);
    const float rowH = lineH * 1.85f;
    const float badge = rowH * 1.1f;
    const float pad = 10.0f * scale;
    const float colGap = 12.0f * scale;
    const float rowGap = 4.0f * scale;
    const float blockH = lineH + ImGui::GetStyle().ItemSpacing.y;

    int humans = 0;
    for (int i = 0; i < rowCount; i++) {
        humans += rows[i].human ? 1 : 0;
    }

    const float lapColW = TextW(font, fs, "L2/3");
    const float timeColW = TextW(font, fs, "0:00.00  +0.00s");
    const float pointsColW = TextW(font, fs, "00/00 pts");

    // Column widths from the widest strings actually in use.
    float charColW = 0.0f;
    for (uint8_t c = 0; c < kNumCharacters; c++) {
        charColW = std::max(charColW, TextW(font, fs, kCharacterNames[c]));
    }
    float nameColW = TextW(font, fs, "CPU");
    for (int i = 0; i < rowCount; i++) {
        if (rows[i].human) {
            nameColW = std::max(nameColW, TextW(font, fs, rows[i].name));
        }
    }
    // The default width must fit names even before their karts appear.
    for (uint8_t slot = 0; slot < kMaxPlayers; slot++) {
        const NetSlot& roster = net.Slot(slot);
        if (!roster.used || roster.name[0] == '\0') {
            continue;
        }
        char displayName[kMaxNameLen];
        snprintf(displayName, sizeof(displayName), "%.10s", roster.name);
        nameColW = std::max(nameColW, TextW(font, fs, displayName));
    }
    char header[32];
    snprintf(header, sizeof(header), "Players %d/%d", humans, (int) kMaxPlayers);
    const float headerW = TextW(font, fs, header);

    // Two extra blocks share this box: the running championship (points per
    // character) and, below it, the karts that have already crossed the line.
    // Both live ONLY while a Grand Prix is actually running (net.GpActive()).
    // After GpOver the scoreboard data - mGpTracks, mGpPoints, mGpFinishers -
    // deliberately survives so the finale can print its map-by-map recap, so
    // counting races (GpNumRaces != 0) says nothing about whether one is live;
    // the old gate leaked the last GP's points and finish board into the very
    // next net Versus race on the same session (owner report: "not resetting
    // after finishing a GP then starting a new versus").
    // Championship points stay visible during a GP.
    const bool gpLive = net.GpActive();
    const bool showPoints = gpLive;

    const uint8_t finished = showPoints ? net.GpFinishCount() : 0;
    const float finishW = FinishBoardWidth(net, scale, colGap, font, fs);
    const float finishH =
        finished ? blockH * 2.0f + rowGap + (float) finished * (lineH + ImGui::GetStyle().ItemSpacing.y) : 0.0f;

    const float liveRowW = badge + colGap + charColW + colGap + nameColW + colGap + lapColW +
                           colGap + timeColW + colGap + pointsColW;
    const float panelW = std::max(
        std::max(liveRowW, finishW) + 2.0f * pad,
        headerW + 2.0f * pad + ImGui::GetStyle().WindowPadding.x * 2.0f);
    const float defaultPanelH = blockH + 6.0f * scale + (float) kMaxPlayers * (rowH + rowGap) + finishH + 2.0f * pad;
    const ImVec2 viewportSize = ImGui::GetMainViewport()->WorkSize;
    const float minPanelW = std::min(120.0f * scale, viewportSize.x);
    const float minPanelH = 1.0f;

    // Set the full default once when the window appears, anchored at the top-left.
    // Positive sizes disable ImGui auto-fit, so later manual resizing is not overwritten.
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetMainViewport()->WorkPos.x + 12.0f * scale,
                                   ImGui::GetMainViewport()->WorkPos.y + 12.0f * scale),
                            ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(panelW, defaultPanelH), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(minPanelW, minPanelH), viewportSize);
    // Do not restore the tiny size saved by the previous reduced-scale HUD.
    // The window still supports mouse resizing for the current session.
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(colGap, 4.0f * scale));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.04f, 0.06f, 0.72f));
    if (ImGui::Begin("Ranking", &mIsVisible, flags)) {
        const float left = ImGui::GetCursorScreenPos().x;
        DrawScaledText(ImGui::GetWindowDrawList(), font, fs, header, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        ImGui::Dummy(ImVec2(0.0f, lineH));
        for (int i = 0; i < rowCount; i++) {
            const RankRow& row = rows[i];
            const ImVec2 rowMin = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();

            // Row band for this machine's own kart so you can find yourself.
            const float rowWidth = ImGui::GetWindowSize().x - 2.0f * pad;
            if (row.pid == 0) {
                dl->AddRectFilled(rowMin, ImVec2(rowMin.x + rowWidth, rowMin.y + rowH),
                                  ImGui::GetColorU32(ImVec4(1.0f, 0.85f, 0.35f, 0.16f)), 4.0f * scale);
            }

            // Rank badge: filled rounded square, number centred inside.
            const bool leading = row.rank == 0;
            const ImU32 badgeBg = ImGui::GetColorU32(leading ? ImVec4(1.0f, 0.78f, 0.15f, 1.0f)
                                                             : ImVec4(0.22f, 0.24f, 0.32f, 1.0f));
            const ImU32 badgeFg =
                ImGui::GetColorU32(leading ? ImVec4(0.08f, 0.06f, 0.0f, 1.0f) : ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
            const ImVec2 badgeMin = rowMin;
            const ImVec2 badgeMax = ImVec2(rowMin.x + badge, rowMin.y + rowH);
            dl->AddRectFilled(badgeMin, badgeMax, badgeBg, 4.0f * scale);
            char rankText[8];
            snprintf(rankText, sizeof(rankText), "%d", (int) row.rank + 1);
            const ImVec2 rankSize(TextW(font, fs, rankText), lineH);
            dl->AddText(font, fs, ImVec2(badgeMin.x + (badge - rankSize.x) * 0.5f, badgeMin.y + (rowH - rankSize.y) * 0.5f),
                        badgeFg, rankText);

            // Column 2: character, in its identity color (Mario red, Luigi
            // green, ...). Column 3: the human's name, or "CPU".
            const ImU32 charCol = ImGui::GetColorU32(CharacterColor(row.character));
            const float charX = left + badge + colGap;
            const ImU32 nameCol = ImGui::GetColorU32(row.human ? ImVec4(0.72f, 0.92f, 1.0f, 1.0f)
                                                               : ImVec4(0.55f, 0.56f, 0.60f, 1.0f));
            const float nameX = charX + charColW + colGap;
            const float textY = rowMin.y + (rowH - lineH) * 0.5f;
            dl->AddText(font, fs, ImVec2(charX, textY), charCol, kCharacterNames[row.character]);
            dl->AddText(font, fs, ImVec2(nameX, textY), nameCol, row.human ? row.name : "CPU");

            const s32 completedLaps = NetPuppet::Instance().LiveCompletedLaps(row.pid);
            const uint32_t lapTotal =
                completedLaps > 0 ? NetPuppet::Instance().LiveLapCompletionCs(row.pid, completedLaps - 1) : 0;
            uint32_t leaderTotal = 0;
            if (completedLaps > 0) {
                for (int other = 0; other < rowCount; ++other) {
                    if (NetPuppet::Instance().LiveCompletedLaps(rows[other].pid) < completedLaps) {
                        continue;
                    }
                    const uint32_t completion =
                        NetPuppet::Instance().LiveLapCompletionCs(rows[other].pid, completedLaps - 1);
                    if (completion != 0 && (leaderTotal == 0 || completion < leaderTotal)) {
                        leaderTotal = completion;
                    }
                }
            }
            char timeText[40];
            if (lapTotal != 0) {
                GpFormatTime(lapTotal, timeText, sizeof(timeText));
            } else {
                snprintf(timeText, sizeof(timeText), "--:--.--");
            }
            const uint32_t gapCs = GpRelativeGapCs(lapTotal, leaderTotal);
            if (gapCs != 0) {
                char gapText[24];
                snprintf(gapText, sizeof(gapText), "  +%u.%02us", gapCs / 100, gapCs % 100);
                strncat(timeText, gapText, sizeof(timeText) - strlen(timeText) - 1);
            }

            char lapText[12];
            snprintf(lapText, sizeof(lapText), "L%d/%d", completedLaps, D_8018D320);
            const float lapX = nameX + nameColW + colGap;
            dl->AddText(font, fs, ImVec2(lapX, textY), ImGui::GetColorU32(ImVec4(0.82f, 0.86f, 0.92f, 1.0f)), lapText);
            const float timeX = lapX + lapColW + colGap;
            dl->AddText(font, fs, ImVec2(timeX, textY), ImGui::GetColorU32(ImVec4(0.82f, 0.86f, 0.92f, 1.0f)),
                        timeText);

            char pointsText[32] = "--";
            if (showPoints) {
                snprintf(pointsText, sizeof(pointsText), "%u pts", (unsigned) net.GpPointsByChar(row.character));
            }
            const float pointsX = timeX + timeColW + colGap;
            dl->AddText(font, fs, ImVec2(pointsX, textY), ImGui::GetColorU32(ImVec4(0.82f, 0.86f, 0.92f, 1.0f)),
                        pointsText);

            // Advance the cursor a full row; all content was absolute-drawn.
            ImGui::Dummy(ImVec2(rowWidth, rowH));
        }
        DrawFinishRows(net, font, fs);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    // Finish-line countdown for everyone still racing, big and centred.
    if (net.GpClosing()) {
        DrawFinishCountdown(net, scale, ImGui::GetMainViewport()->WorkPos.y + 96.0f * scale);
    }

    // ---- join/leave banners (top-right, window-scaled) ----
    DrawFeedBanners();

    SyncVisibilityConsoleVariable();
}

} // namespace SK::Net
