// "Multiplayer" page in the settings menu: host/join a LAN session, show the
// lobby roster, ready up, and (host) start the race. All game-side state lives
// in SK::Net::NetSession; this file only draws and calls into it.

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "engine/network/NetProtocol.h"
#include "engine/network/NetSession.h"
#include "port/Game.h" // gTrackRegistry
#include "port/ui/PortMenu.h"

extern "C" int NetBattleDebugEnabled(void);
extern "C" void NetBattleLog(const char* line);

namespace GameUI {
extern std::shared_ptr<PortMenu> mPortMenu;
} // namespace GameUI

namespace {

using SK::Net::Fnv1a;
using SK::Net::kDefaultPort;
using SK::Net::kMaxPlayers;
using SK::Net::kMaxGpTracks;
using SK::Net::kCharacterNames;
using SK::Net::kNumCharacters;
using SK::Net::kMaxNameLen;
using SK::Net::NetSession;
using SK::Net::Role;
using SK::Net::SessionState;
using SK::Net::GameMode;
using SK::Net::IsBattleArenaHash;

char sPlayerName[kMaxNameLen] = "Player";
char sHostIp[64] = "127.0.0.1";
int sPort = (int) kDefaultPort;

// Grand Prix setup lives in the same config file as the rest of this page
// (spaghettify.cfg.json): the track list as gMultiplayer.GpTrack0..7 plus the
// finish-line timer. The list is stored positionally and sorted alphabetically.
std::string GpTrackKey(size_t index) {
    return std::string("gMultiplayer.GpTrack") + std::to_string(index);
}

// Writes every slot and CLEARS the ones past the end, otherwise deleting a track
// would leave its hash behind and the next launch would quietly resurrect it.
void SaveGpTrackList(const std::vector<uint32_t>& tracks) {
    for (size_t i = 0; i < (size_t) kMaxGpTracks; i++) {
        const std::string key = GpTrackKey(i);
        if (i < tracks.size()) {
            CVarSetInteger(key.c_str(), (int32_t) tracks[i]);
        } else {
            CVarClear(key.c_str());
        }
    }
    CVarSave();
}

std::string TrackNameForHash(uint32_t hash);

void SortGpTrackList(std::vector<uint32_t>& tracks) {
    std::sort(tracks.begin(), tracks.end(), [](uint32_t a, uint32_t b) {
        const std::string nameA = TrackNameForHash(a);
        const std::string nameB = TrackNameForHash(b);
        return nameA != nameB ? nameA < nameB : a < b;
    });
}

// Reads the positional slots back in order. Hashes are stored as signed integers
// (the CVar bridge has no unsigned type); the round trip preserves the bit pattern.
std::vector<uint32_t> LoadGpTrackList() {
    std::vector<uint32_t> tracks;
    for (size_t i = 0; i < (size_t) kMaxGpTracks; i++) {
        const int32_t hash = CVarGetInteger(GpTrackKey(i).c_str(), 0);
        if (hash != 0) {
            tracks.push_back((uint32_t) hash);
        }
    }
    SortGpTrackList(tracks);
    return tracks;
}

// Every field on this page persists through the CVar system (spaghettify.
// cfg.json next to the exe): name, host IP and port here; the last role on
// Host/Join; character and track from the lobby combos below. A bare launch
// reads them all back in Game.cpp::ApplyNetLaunchArgs, where command line
// flags override. Loaded on first draw, by which point the Context exists.
void LoadPersistentFields() {
    static bool sLoaded = false;
    if (sLoaded) {
        return;
    }
    sLoaded = true;
    snprintf(sPlayerName, sizeof(sPlayerName), "%s", CVarGetString("gMultiplayer.Name", "Player"));
    snprintf(sHostIp, sizeof(sHostIp), "%s", CVarGetString("gMultiplayer.HostIp", "127.0.0.1"));
    sPort = (int) CVarGetInteger("gMultiplayer.Port", (int) kDefaultPort);
    if (sPort < 1 || sPort > 65535) {
        sPort = (int) kDefaultPort;
    }
}

void SavePersistentFields(const char* role = nullptr) {
    CVarSetString("gMultiplayer.Name", sPlayerName);
    CVarSetString("gMultiplayer.HostIp", sHostIp);
    CVarSetInteger("gMultiplayer.Port", sPort >= 1 && sPort <= 65535 ? sPort : (int) kDefaultPort);
    if (role != nullptr) {
        CVarSetString("gMultiplayer.LastRole", role);
    }
    CVarSave();
}

// Character display names: shared single source in NetProtocol.h (the race
// overlay's rank list uses the same order).
const char* const* const kCharacters = SK::Net::kCharacterNames;

// Engine character order (gCharacterSelections indices).
const char* CharacterName(uint8_t character) {
    return character < 8 ? kCharacters[character] : "?";
}

// Hash -> display name for the lobby summary (best effort across installs).
std::string TrackNameForHash(uint32_t hash) {
    for (const TrackInfo* info : gTrackRegistry.GetAllInfo()) {
        if (info && Fnv1a(info->ResourceName.c_str()) == hash) {
            return info->Name.empty() ? info->ResourceName : info->Name;
        }
    }
    return "<not installed>";
}

// First selectable registry track for the requested lobby mode. Used when the
// host switches Versus <-> Battle and the old pick belongs to the other mode:
// the arena/track sets are disjoint, so a mode switch must re-pick rather than
// carry an invalid hash that StartBattle would refuse (task 4 decision).
uint32_t FirstTrackHashForMode(bool battle) {
    for (const TrackInfo* info : gTrackRegistry.GetAllInfo()) {
        if (!info || info->ResourceName == "mk:podium_ceremony") {
            continue;
        }
        if (info->Battle == battle) {
            return Fnv1a(info->ResourceName.c_str());
        }
    }
    return 0;
}

void DrawSessionWidgets(WidgetInfo& info) {
    NetSession& net = NetSession::Instance();
    ImGuiIO& io = ImGui::GetIO();
    ImGui::PushItemWidth(250.0f * io.FontGlobalScale);
    LoadPersistentFields();

    if (net.GetRole() == Role::Offline) {
        // Stacked vertically: the menu column is too narrow for a one-row
        // name+host+ip+join layout (Join used to clip off-screen).
        // The name persists as soon as it differs from the stored value, so a typed
        // name survives without any Enter/deactivation event. Guarded against the
        // empty string: writing "" would make the next boot's HostGame("") fall
        // through to the "Player" default, which is the exact bug this fixes.
        ImGui::InputText("Player name", sPlayerName, sizeof(sPlayerName));
        if (sPlayerName[0] != '\0' && strcmp(sPlayerName, CVarGetString("gMultiplayer.Name", "Player")) != 0) {
            CVarSetString("gMultiplayer.Name", sPlayerName);
            CVarSave();
        }
        if (ImGui::Button("Host game")) {
            SavePersistentFields("host");
            net.HostGame(sPlayerName, (uint16_t) (sPort >= 1 && sPort <= 65535 ? sPort : kDefaultPort));
        }
        ImGui::InputText("Host IP", sHostIp, sizeof(sHostIp));
        ImGui::InputInt("Port", &sPort);
        if (sPort < 1) {
            sPort = 1;
        }
        if (sPort > 65535) {
            sPort = 65535;
        }
        if (ImGui::Button("Join game")) {
            SavePersistentFields("join");
            net.JoinGame(sHostIp, sPlayerName, (uint16_t) sPort);
        }
        ImGui::Separator();
        if (ImGui::Button("Solo ghost test")) {
            net.StartSoloTest(sPlayerName);
        }
        ImGui::TextWrapped("Solo spawns a synthetic ghost kart in the race so the net puppet path can be "
                           "tested with a single client.");
    } else {
        // Roster: who is in, and which character each of them locked.
        ImGui::Text("%s", net.GetRole() == Role::Host ? "Hosting" : "Joined");
        // The launcher auto-joins at boot, so the Offline-only name field above is
        // never reachable. Let the player rename themselves HERE, in the lobby: the
        // edit persists to the config AND is pushed to the live session (host updates
        // slot 0, client sends a Rename the host folds into the roster), so the new
        // name shows on every machine without a rejoin. Empty is ignored (see above).
        ImGui::InputText("Your name", sPlayerName, sizeof(sPlayerName));
        if (sPlayerName[0] != '\0' && strcmp(sPlayerName, CVarGetString("gMultiplayer.Name", "Player")) != 0) {
            CVarSetString("gMultiplayer.Name", sPlayerName);
            CVarSave();
            net.SetPlayerName(sPlayerName); // pushes the new name to the live session
        }
        const uint8_t localSlot = net.LocalSlot();
        int localCharacter = 0;
        for (uint8_t i = 0; i < kMaxPlayers; i++) {
            const auto& slot = net.Slot(i);
            if (!slot.used) {
                continue;
            }
            if (i == localSlot) {
                localCharacter = slot.character;
            }
            ImGui::Text("  %s - %s%s", slot.name, CharacterName(slot.character),
                        i == localSlot ? "  (you)" : "");
        }
        ImGui::TextUnformatted(net.StatusMessage());

        if (net.IsSpectator()) {
            // v10: we joined while a race was running. The roster above shows
            // who is driving what; these are the AI karts the host will hand
            // over. Picking one commits: the host replies with the same
            // Welcome+Start+Handoff a mid-race joiner gets and our scene builds
            // mid-field, already racing.
            ImGui::TextUnformatted("A race is running. Take over a kart to join it:");
            bool anyTakeable = false;
            for (int i = 0; i < kMaxPlayers; i++) {
                const auto& slot = net.Slot((uint8_t) i);
                if (slot.used || !slot.takeable) {
                    continue;
                }
                anyTakeable = true;
                // ID keyed by the row, not the label: two rows showing the same
                // character must never collide in this scope's ID stack.
                ImGui::PushID(i);
                char label[64];
                snprintf(label, sizeof(label), "Take over %s", CharacterName(slot.character));
                if (ImGui::Button(label)) {
                    net.RequestTakeover((uint8_t) i);
                }
                ImGui::PopID();
            }
            if (!anyTakeable) {
                ImGui::TextDisabled("No karts available right now");
            }
        } else if (net.GetState() == SessionState::Lobby || net.BattleResultHold()) {
            // Restore the remembered character once per session, unless another
            // player already claimed it (host picks defaults on join).
            static Role sPrevRole = Role::Offline;
            static bool sCharRestored = false;
            if (net.GetRole() != sPrevRole) {
                sPrevRole = net.GetRole();
                sCharRestored = false;
            }
            if (!sCharRestored) {
                sCharRestored = true;
                const int saved = (int) CVarGetInteger("gMultiplayer.Character", -1);
                if (saved >= 0 && saved < kNumCharacters &&
                    !net.IsCharacterTaken((uint8_t) saved, localSlot)) {
                    net.SetCharacter((uint8_t) saved);
                }
            }
            // Character combo: entries other players hold are disabled, so two
            // players can never race as the same character.
            bool taken[kNumCharacters];
            for (int c = 0; c < kNumCharacters; c++) {
                taken[c] = net.IsCharacterTaken((uint8_t) c, localSlot);
            }
            bool anyAvailable = false;
            for (int c = 0; c < kNumCharacters; c++) {
                anyAvailable |= !taken[c];
            }
            if (!anyAvailable) {
                ImGui::TextDisabled("All characters are taken");
            } else {
                const std::string preview = CharacterName((uint8_t) localCharacter);
                if (ImGui::BeginCombo("Character", preview.c_str())) {
                    for (int c = 0; c < kNumCharacters; c++) {
                        ImGui::BeginDisabled(taken[c]);
                        if (ImGui::Selectable(kCharacters[c], c == localCharacter)) {
                            net.SetCharacter((uint8_t) c);
                            CVarSetInteger("gMultiplayer.Character", c);
                            CVarSave();
                        }
                        if (taken[c]) {
                            ImGui::SameLine(140);
                            ImGui::TextDisabled("taken");
                        }
                        ImGui::EndDisabled();
                    }
                    ImGui::EndCombo();
                }
            }

            if (net.GetRole() == Role::Host) {
                // AI opponents fill the grid rows nobody has joined, from the
                // pole backwards. Sent with Start so both machines spawn the
                // same field.
                const int freeRows = kMaxPlayers - (int) net.NumOccupiedSlots();
                // Restore the remembered pick once per hosted session (clamped
                // to the rows the lobby actually leaves free).
                //
                // The latch must fire on the Offline->Host EDGE, not on "role differs
                // from last seen". A leave -> re-host inside one process goes
                // Host->Offline->Host, so the last-seen role is still Host and a
                // naive != check never re-arms: the restore is skipped and the CPU
                // count stays at the 7 that NetSession::Leave() reset it to (CC is
                // unaffected because Leave() never resets mCcSpeed). Tracking the
                // previous role and re-arming only when it WAS Offline catches every
                // fresh hosting, including a same-process re-host.
                static bool sCpuRestored = false;
                static Role sCpuPrevRole = Role::Offline;
                const Role cpuRole = net.GetRole();
                if (cpuRole == Role::Host && sCpuPrevRole != Role::Host) {
                    sCpuRestored = false; // fresh hosting session: re-apply the pick
                }
                sCpuPrevRole = cpuRole;
                if (!sCpuRestored) {
                    sCpuRestored = true;
                    int savedCpus = (int) CVarGetInteger("gMultiplayer.CpuCount", 0);
                    if (savedCpus < 0) {
                        savedCpus = 0;
                    }
                    // Clamp to the rows the lobby leaves free, but NEVER let a small
                    // freeRows silently zero a pick the host made earlier: the saved
                    // value is the host's intent, and it is re-clamped for real when a
                    // guest joins (NetSession clamps on join and on StartRace). Zeroing
                    // it here is what made a re-hosted session forget the CPU count.
                    if (savedCpus > freeRows) {
                        savedCpus = freeRows;
                    }
                    if (savedCpus != net.CpuCount()) {
                        net.SetCpuCount((uint8_t) savedCpus);
                    }
                }
                int cpus = net.CpuCount();
                if (cpus > freeRows) {
                    cpus = freeRows;
                }
                ImGui::BeginDisabled(freeRows <= 0);
                if (ImGui::SliderInt("CPU opponents", &cpus, 0, freeRows > 0 ? freeRows : 0)) {
                    net.SetCpuCount((uint8_t) cpus);
                    CVarSetInteger("gMultiplayer.CpuCount", cpus);
                    CVarSave();
                }
                ImGui::EndDisabled();

                // v23 CC speed (host-authoritative): the host picks the CC value
                // every machine races at. Sent with Start, so guests adopt it
                // automatically. Default 150 = vanilla CC_150.
                static bool sCcRestored = false;
                static Role sCcRole = Role::Offline;
                if (net.GetRole() != sCcRole) {
                    sCcRole = net.GetRole();
                    sCcRestored = false;
                }
                if (!sCcRestored) {
                    sCcRestored = true;
                    int savedCc = (int) CVarGetInteger("gMultiplayer.CcSpeed", 150);
                    if (savedCc < 50) {
                        savedCc = 50;
                    }
                    if (savedCc > 1000) {
                        savedCc = 1000;
                    }
                    net.SetCcSpeed((float) savedCc);
                }
                // Fixed CC classes, not a continuous slider. This ImGui build has no
                // step parameter on any slider, and a snap-after-drag slider still lets
                // you land on e.g. 753 before it jumps - which reads as broken. A combo
                // can only ever select one of the fixed stops, so the value is always
                // exact. The list is the owner's requested set.
                static const int kCcChoices[] = { 50, 100, 150, 200, 300, 500, 700, 1000 };
                const int curCc = (int) net.CcSpeed();
                std::string ccLabel = std::to_string(curCc) + " CC" + (curCc > 150 ? " [experimental]" : "");
                if (ImGui::BeginCombo("CC speed", ccLabel.c_str())) {
                    for (const int choice : kCcChoices) {
                        const bool selected = choice == curCc;
                        char label[48];
                        snprintf(label, sizeof(label), "%d CC%s", choice, choice > 150 ? " [experimental]" : "");
                        if (ImGui::Selectable(label, selected)) {
                            net.SetCcSpeed((float) choice);
                            CVarSetInteger("gMultiplayer.CcSpeed", choice);
                            CVarSave();
                        }
                    }
                    ImGui::EndCombo();
                }
            } else {
                ImGui::Text("CPU opponents: %d", net.CpuCount());
                ImGui::Text("CC speed: %d CC%s", (int) net.CcSpeed(),
                            net.CcSpeed() > 150.0f ? " [experimental]" : "");
            }

            // Grand Prix map list: host builds up to kMaxGpTracks alphabetically.
            // Guests get the frozen sequence with GpStart, so it is host-only UI here.
            if (net.GetRole() == Role::Host) {
                static std::vector<uint32_t> sGpTracks;
                static bool sGpTrackRestored = false;
                static Role sGpRole = Role::Offline;
                if (net.GetRole() != sGpRole) {
                    sGpRole = net.GetRole();
                    sGpTrackRestored = false;
                }
                if (!sGpTrackRestored) {
                    sGpTrackRestored = true;
                    sGpTracks = LoadGpTrackList();
                    const long long savedClose = CVarGetInteger("gMultiplayer.GpCloseSeconds", 0);
                    if (savedClose != 0) {
                        net.SetGpCloseSeconds((uint16_t) savedClose);
                    }
                    const long long savedBattle = CVarGetInteger("gMultiplayer.BattleSeconds", 0);
                    if (savedBattle != 0) {
                        net.SetBattleSeconds((uint16_t) savedBattle);
                    }
                }
                ImGui::SeparatorText("Grand Prix");
                // Iterate by index and break after the first removal: erasing shifts
                // every later entry down into the slot still being visited, so the
                // old loop skipped a row and drew ImGui::PopID without its PushID.
                for (size_t i = 0; i < sGpTracks.size(); i++) {
                    ImGui::PushID((int) i);
                    std::string trackLabel = TrackNameForHash(sGpTracks[i]);
                    if (IsBattleArenaHash(sGpTracks[i])) {
                        trackLabel += " [battle]";
                    }
                    ImGui::Text("%d. %s", (int) i + 1, trackLabel.c_str());
                    ImGui::SameLine();
                    if (ImGui::SmallButton("X")) {
                        sGpTracks.erase(sGpTracks.begin() + i);
                        SaveGpTrackList(sGpTracks);
                        ImGui::PopID();
                        break;
                    }
                    ImGui::PopID();
                }
                if ((int) sGpTracks.size() < kMaxGpTracks) {
                    if (ImGui::BeginCombo("Add track", "+")) {
                        // Keep the picker and the selected list alphabetized, with
                        // Battle maps visibly tagged in both.
                        std::vector<const TrackInfo*> choices;
                        for (const TrackInfo* info : gTrackRegistry.GetAllInfo()) {
                            if (info && info->ResourceName != "mk:podium_ceremony") {
                                choices.push_back(info);
                            }
                        }
                        std::sort(choices.begin(), choices.end(), [](const TrackInfo* a, const TrackInfo* b) {
                            return a->Name < b->Name;
                        });
                        for (const TrackInfo* info : choices) {
                            std::string label = info->Name + (info->Battle ? " [battle]" : "");
                            const uint32_t hash = Fnv1a(info->ResourceName.c_str());
                            if (ImGui::Selectable(label.c_str())) {
                                sGpTracks.push_back(hash);
                                SortGpTrackList(sGpTracks);
                                SaveGpTrackList(sGpTracks);
                            }
                        }
                        ImGui::EndCombo();
                    }
                }
                // Normal races keep the finish-line window. Battle entries use
                // this independent match clock instead.
                int closeSecs = net.GpCloseSeconds();
                if (ImGui::SliderInt("Finish-line timer (s)", &closeSecs, 30, 300, "%d s")) {
                    net.SetGpCloseSeconds((uint16_t) closeSecs);
                    CVarSetInteger("gMultiplayer.GpCloseSeconds", closeSecs);
                    CVarSave();
                }
                int battleSecs = net.BattleSeconds();
                if (ImGui::SliderInt("Battle timer (s)", &battleSecs, 30, 600, "%d s")) {
                    net.SetBattleSeconds((uint16_t) battleSecs);
                    CVarSetInteger("gMultiplayer.BattleSeconds", battleSecs);
                    CVarSave();
                }
                // Hide the live scoring (the points panel and the finished
                // board in the race overlay) and hold all of it for the finale
                // instead. Scoring itself is unaffected. Each machine keeps
                // its own choice: it is a pure display toggle, so the two
                // screens may differ without any desync risk.
                bool reveal = CVarGetInteger("gMultiplayer.GpRevealPoints", 1) != 0;
                if (ImGui::Checkbox("Reveal points during the GP", &reveal)) {
                    CVarSetInteger("gMultiplayer.GpRevealPoints", reveal ? 1 : 0);
                    CVarSave();
                }
                ImGui::BeginDisabled(sGpTracks.empty());
                if (ImGui::Button("Start Grand Prix")) {
                    net.StartGrandPrix(sGpTracks);
                }
                ImGui::EndDisabled();
            } else if (net.GpActive()) {
                ImGui::Text("Grand Prix: %d races", (int) net.GpNumRaces());
            }
        } else if (net.GetState() == SessionState::Racing && !net.BattleResultHold()) {
            ImGui::TextUnformatted("Race in progress...");
        } else if (net.GpHolding()) {
            ImGui::Text("Race %d/%d done - next track loading...", (int) net.GpRaceIndex() + 1,
                        (int) net.GpNumRaces());
        } else if (net.GpNumRaces() != 0 &&
                   (net.GpEndStartSeq() == 0 || net.StartSeq() <= net.GpEndStartSeq())) {
            // GP finished and nothing has been raced since: the scoreboard is
            // the finale, offer another one. (A race started after the GP ends
            // this chapter; same watermark the finale board uses, so a stale
            // result cannot leak into a fresh Versus.)
            uint8_t order[kNumCharacters];
            const uint8_t n = net.GpStandings(order);
            if (n > 0) {
                ImGui::SeparatorText("Grand Prix result");
                for (uint8_t i = 0; i < n; i++) {
                    ImGui::Text("%d. %-8s %u pts", (int) i + 1, kCharacterNames[order[i]],
                                (unsigned) net.GpPointsByChar(order[i]));
                }
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Leave")) {
            // Persist the host's CPU pick before the session dies, so the next
            // hosted session restores it. The slider only saves on a manual drag;
            // leaving (or the race ending) never touched the CVar, so a pick made
            // earlier could be lost if anything reset it in between. Saving here
            // makes the value survive a leave -> re-host cycle.
            if (net.GetRole() == Role::Host) {
                CVarSetInteger("gMultiplayer.CpuCount", (int32_t) net.CpuCount());
                CVarSetInteger("gMultiplayer.CcSpeed", (int32_t) net.CcSpeed());
                CVarSave();
            }
            net.Leave();
        }
    }
    ImGui::PopItemWidth();
}

void RegisterMultiplayerWidgets() {
    // Lives under the existing Enhancements section (same pattern as
    // FreecamWindow) so no new menu-entry cvar is needed.
    GameUI::mPortMenu->AddSidebarEntry("Enhancements", "Multiplayer", 1);
    WidgetPath path = { "Enhancements", "Multiplayer", SECTION_COLUMN_1 };
    GameUI::mPortMenu->AddWidget(path, "LAN Multiplayer", WIDGET_CUSTOM)
        .CustomFunction([](WidgetInfo& info) { DrawSessionWidgets(info); });
}

static RegisterMenuInitFunc sInitFunc(RegisterMultiplayerWidgets);

} // namespace
