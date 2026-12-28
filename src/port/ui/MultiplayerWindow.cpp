// "Multiplayer" page in the settings menu: host/join a LAN session, show the
// lobby roster, ready up, and (host) start the race. All game-side state lives
// in SK::Net::NetSession; this file only draws and calls into it.

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <fast/Fast3dGui.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <ship/window/gui/resource/GuiTexture.h>
#include <spdlog/spdlog.h>

#include "CharacterPreview.h"

#include "engine/network/NetProtocol.h"
#include "engine/network/NetSession.h"
#include "menu_items.h"
#include "engine/RaceManager.h"
#include "engine/World.h"
#include "port/Game.h" // gTrackRegistry
#include "port/ui/PortMenu.h"

extern "C" {
#include "update_objects.h"
}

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

const char* TrackPreviewResource(const TrackInfo* info) {
    // Built-in tracks are registered in the same order as the original menu's
    // preview table. Custom tracks receive later IDs and use minimap.png instead.
    constexpr uint32_t kOriginalPreviewCount = 20;
    if (info == nullptr || info->Id >= kOriginalPreviewCount ||
        info->ResourceName.rfind("mk:", 0) != 0) {
        return nullptr;
    }
    const MenuTexture* preview = D_800E7D74[info->Id];
    if (preview == nullptr || preview->textureData == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<const char*>(preview->textureData);
}

const TrackInfo* FindTrackInfo(uint32_t hash) {
    for (const TrackInfo* info : gTrackRegistry.GetAllInfo()) {
        if (info != nullptr && Fnv1a(info->ResourceName.c_str()) == hash) {
            return info;
        }
    }
    return nullptr;
}

struct TrackPreviewImage {
    ImTextureID texture = 0;
    ImVec2 size = ImVec2(0.0f, 0.0f);
};

TrackPreviewImage LoadTrackPreview(const TrackInfo* info, float maxHeight, float maxWidth = 0.0f) {
    TrackPreviewImage result;
    if (info == nullptr || maxHeight <= 0.0f) {
        return result;
    }

    auto context = Ship::Context::GetRawInstance();
    if (context == nullptr) {
        return result;
    }
    auto gui = context->GetWindow()->GetGui();
    auto fast3dGui = std::dynamic_pointer_cast<Fast::Fast3dGui>(gui);
    if (fast3dGui == nullptr) {
        return result;
    }
    auto resources = context->GetResourceManager();
    if (resources == nullptr) {
        return result;
    }

    const char* preview = TrackPreviewResource(info);
    std::string cacheName;
    if (preview != nullptr) {
        cacheName = std::string("track-preview:") + preview;
    } else if (!info->Path.empty()) {
        cacheName = "track-preview:" + info->Path + "/minimap.png";
    } else {
        return result;
    }

    // Avoid resource work on every frame once the GUI texture is cached.
    if (!fast3dGui->HasTextureByName(cacheName)) {
        if (preview != nullptr) {
            auto texture = std::dynamic_pointer_cast<Fast::Texture>(resources->LoadResource(preview, true));
            if (texture != nullptr) {
                fast3dGui->LoadGuiTexture(cacheName, *texture);
            }
        } else {
            const std::string imagePath = info->Path + "/minimap.png";
            auto archives = resources->GetArchiveManager();
            if (archives != nullptr && archives->HasFile(imagePath)) {
                auto archive = archives->GetArchiveFromFile(imagePath);
                if (archive != nullptr) {
                    auto initData = std::make_shared<Ship::ResourceInitData>();
                    initData->Parent = archive;
                    initData->Format = RESOURCE_FORMAT_BINARY;
                    initData->Type = RESOURCE_TYPE_GUI_TEXTURE;
                    initData->ResourceVersion = 0;
                    initData->Path = imagePath;
                    auto image = std::dynamic_pointer_cast<Ship::GuiTexture>(
                        resources->LoadResource(imagePath, true, initData));
                    if (image != nullptr && image->Data != nullptr && image->Metadata.Width > 0 &&
                        image->Metadata.Height > 0) {
                        fast3dGui->LoadTextureFromResource(cacheName, image);
                    }
                }
            }
        }
    }

    if (!fast3dGui->HasTextureByName(cacheName)) {
        return result;
    }
    result.texture = fast3dGui->GetTextureByName(cacheName);
    if (result.texture == 0) {
        return TrackPreviewImage{};
    }
    result.size = fast3dGui->GetTextureSize(cacheName);
    if (result.size.x <= 0.0f || result.size.y <= 0.0f) {
        result.size = ImVec2(128.0f, 78.0f);
    }
    float scale = maxHeight / result.size.y;
    if (maxWidth > 0.0f) {
        scale = std::min(scale, maxWidth / result.size.x);
    }
    result.size = ImVec2(result.size.x * scale, result.size.y * scale);
    return result;
}

float DrawTrackPreview(const TrackInfo* info, float maxHeight, const ImVec2* position = nullptr,
                       float maxWidth = 0.0f) {
    const TrackPreviewImage image = LoadTrackPreview(info, maxHeight, maxWidth);
    if (image.texture == 0) {
        return 0.0f;
    }
    if (position != nullptr) {
        ImGui::GetWindowDrawList()->AddImage(image.texture, *position,
                                             ImVec2(position->x + image.size.x, position->y + image.size.y));
    } else {
        ImGui::Image(image.texture, image.size);
    }
    return image.size.x;
}

TrackPreviewImage LoadCharacterPreview(int character, float maxHeight, float maxWidth) {
    TrackPreviewImage result;
    if (character < 0 || character >= kNumCharacters || maxHeight <= 0.0f) {
        return result;
    }

    auto context = Ship::Context::GetRawInstance();
    if (context == nullptr || context->GetResourceManager() == nullptr) {
        return result;
    }
    auto fast3dGui = std::dynamic_pointer_cast<Fast::Fast3dGui>(context->GetWindow()->GetGui());
    if (fast3dGui == nullptr) {
        return result;
    }

    const std::string cacheName = "character-preview:" + std::to_string(character);
    if (!fast3dGui->HasTextureByName(cacheName)) {
        const char* portrait = reinterpret_cast<const char*>(gPortraitTextures[character]);
        const char* palette = reinterpret_cast<const char*>(gPortraitTLUTs[character]);
        if (portrait == nullptr || palette == nullptr) {
            return result;
        }
        auto texture = std::dynamic_pointer_cast<Fast::Texture>(
            context->GetResourceManager()->LoadResource(portrait, true));
        auto paletteTexture = std::dynamic_pointer_cast<Fast::Texture>(
            context->GetResourceManager()->LoadResource(palette, true));
        if (texture != nullptr && paletteTexture != nullptr &&
            texture->Type == Fast::TextureType::Palette8bpp) {
            CharacterPreview::RgbaImage image;
            if (CharacterPreview::DecodeCi8Rgba(texture->ImageData, texture->ImageDataSize, paletteTexture->ImageData,
                                                paletteTexture->ImageDataSize, texture->Width, texture->Height,
                                                image)) {
                auto pixels = std::make_shared<std::vector<char>>(image.pixels.begin(), image.pixels.end());
                Fast::Texture converted;
                converted.Type = Fast::TextureType::RGBA32bpp;
                converted.Width = image.width;
                converted.Height = image.height;
                converted.Flags = 0;
                converted.HByteScale = 1.0f;
                converted.VPixelScale = 1.0f;
                converted.ImageDataSize = static_cast<uint32_t>(pixels->size());
                converted.mImageBuffer = pixels;
                converted.ImageData = reinterpret_cast<uint8_t*>(pixels->data());
                fast3dGui->LoadGuiTexture(cacheName, converted);
            } else {
                SPDLOG_WARN("[Multiplayer] Could not decode CI8 portrait for character {}: invalid dimensions or data",
                            character);
            }
        } else if (texture != nullptr) {
            SPDLOG_WARN("[Multiplayer] Portrait for character {} is not CI8; using existing texture loader", character);
            fast3dGui->LoadGuiTexture(cacheName, *texture, palette);
        }
    }

    if (!fast3dGui->HasTextureByName(cacheName)) {
        return result;
    }
    result.texture = fast3dGui->GetTextureByName(cacheName);
    result.size = fast3dGui->GetTextureSize(cacheName);
    if (result.texture == 0 || result.size.x <= 0.0f || result.size.y <= 0.0f) {
        return TrackPreviewImage{};
    }
    float scale = maxHeight / result.size.y;
    if (maxWidth > 0.0f) {
        scale = std::min(scale, maxWidth / result.size.x);
    }
    result.size = ImVec2(result.size.x * scale, result.size.y * scale);
    return result;
}

char sPlayerName[kMaxNameLen] = "Player";
char sHostIp[64] = "192.168.1.1";
int sPort = (int) kDefaultPort;

// Grand Prix setup lives in the same config file as the rest of this page
// (spaghettify.cfg.json): the track list as gMultiplayer.GpTrack0..7 plus the
// finish-line timer. Slots preserve the host's selection and reordering sequence.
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
    snprintf(sHostIp, sizeof(sHostIp), "%s", CVarGetString("gMultiplayer.HostIp", "192.168.1.1"));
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

bool DrawCompactSlider(const char* label, int32_t* value, int32_t min, int32_t max, const char* format) {
    ImGui::PushID(label);
    const int32_t previousValue = *value;
    char valueText[64];
    snprintf(valueText, sizeof(valueText), format, *value);
    char labelText[128];
    snprintf(labelText, sizeof(labelText), "%s: %s", label, valueText);
    const float availableWidth = ImGui::GetContentRegionAvail().x;
    const float labelWidth = ImGui::CalcTextSize(labelText).x;
    const float sliderWidth = std::min(420.0f * ImGui::GetIO().FontGlobalScale,
                                       std::max(120.0f, availableWidth - labelWidth - 16.0f));
    ImGui::TextUnformatted(labelText);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(sliderWidth);
    const bool changed = ImGui::SliderInt("##slider", value, min, max, "");
    ImGui::PopID();
    return changed || *value != previousValue;
}

std::string ItemName(uint32_t id) {
    for (const ItemInfo* info : gItemRegistry.GetAllInfo()) {
        if (info != nullptr && info->Id == id) {
            return info->Name;
        }
    }
    return "Unknown item";
}

uint32_t DefaultDropPercent(uint8_t itemId, uint8_t rank) {
    World* world = GetWorld();
    if (world == nullptr) {
        return 0;
    }
    RandomItemTable* table = world->GetRaceManager().GetHumanItemTable();
    if (table == nullptr) {
        table = gItemTableRegistry.Get("mk:human_grand_prix");
    }
    return table == nullptr ? 0 : table->DropPercent(itemId, rank);
}

void DrawItemRuleControls(NetSession& net) {
    ImGui::SeparatorText("Item rules");
    std::vector<SK::Net::ItemRule> rules(net.ItemRules(), net.ItemRules() + net.ItemRuleCount());
    static int selectedItem = -1;
    static int selectedRule = -1;
    bool changed = false;
    if (selectedRule >= (int) rules.size()) {
        selectedRule = -1;
    }

    ImGui::TextUnformatted("Items without a rule use the default item table.");
    if (ImGui::Button("Add rule")) {
        ImGui::OpenPopup("Add item rule");
    }
    if (ImGui::BeginPopup("Add item rule")) {
        for (const ItemInfo* info : gItemRegistry.GetAllInfo()) {
            if (info == nullptr || info->Id >= 16) {
                continue;
            }
            const bool alreadyRuled = std::any_of(rules.begin(), rules.end(), [&](const SK::Net::ItemRule& rule) {
                return rule.itemId == info->Id;
            });
            ImGui::BeginDisabled(alreadyRuled || rules.size() >= SK::Net::kMaxItemRules);
            if (ImGui::Selectable(info->Name.c_str())) {
                selectedItem = (int) info->Id;
                selectedRule = -1;
            }
            ImGui::EndDisabled();
        }
        ImGui::EndPopup();
    }

    if (selectedItem >= 0 && selectedRule < 0) {
        SK::Net::ItemRule rule{};
        rule.itemId = (uint8_t) selectedItem;
        rule.mode = (uint8_t) SK::Net::ItemRuleMode::Limit;
        rule.rankMin = 0;
        rule.rankMax = SK::Net::kMaxPlayers - 1;
        for (uint8_t rank = 0; rank < SK::Net::kMaxPlayers; rank++) {
            rule.rankWeight[rank] = (uint8_t) DefaultDropPercent(rule.itemId, rank);
        }
        rules.push_back(rule);
        selectedRule = (int) rules.size() - 1;
        selectedItem = -1;
        changed = true;
    }

    ImGui::TextUnformatted("Custom rules:");
    for (size_t i = 0; i < rules.size(); i++) {
        ImGui::PushID((int) i);
        const bool selected = selectedRule == (int) i;
        if (ImGui::Selectable((ItemName(rules[i].itemId) + (rules[i].mode == (uint8_t) SK::Net::ItemRuleMode::Ban
                                                                     ? " [Ban]"
                                                                     : " [Limit]")).c_str(),
                              selected)) {
            selectedRule = (int) i;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("X")) {
            rules.erase(rules.begin() + i);
            selectedRule = -1;
            changed = true;
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }

    if (selectedRule >= 0 && selectedRule < (int) rules.size()) {
        SK::Net::ItemRule& rule = rules[selectedRule];
        const char* modeLabel = rule.mode == (uint8_t) SK::Net::ItemRuleMode::Ban ? "Ban" : "Limit";
        if (ImGui::BeginCombo("Mode", modeLabel)) {
            if (ImGui::Selectable("Limit", rule.mode != (uint8_t) SK::Net::ItemRuleMode::Ban)) {
                rule.mode = (uint8_t) SK::Net::ItemRuleMode::Limit;
                changed = true;
            }
            if (ImGui::Selectable("Ban", rule.mode == (uint8_t) SK::Net::ItemRuleMode::Ban)) {
                rule.mode = (uint8_t) SK::Net::ItemRuleMode::Ban;
                changed = true;
            }
            ImGui::EndCombo();
        }
        if (rule.mode == (uint8_t) SK::Net::ItemRuleMode::Ban) {
            ImGui::TextDisabled("This item is banned for every rank and kart.");
        } else {
            int seconds = rule.globalSeconds;
            if (DrawCompactSlider("Global cooldown", &seconds, 0, 300, "%d s")) {
                rule.globalSeconds = (uint16_t) seconds;
                changed = true;
            }
            ImGui::TextUnformatted("Drop chance by rank (0% = never; >0% = possible; default shown)");
            for (uint8_t rank = 0; rank < SK::Net::kMaxPlayers; rank++) {
                int weight = rule.rankWeight[rank];
                const uint32_t defaultWeight = DefaultDropPercent(rule.itemId, rank);
                if (DrawCompactSlider(("Rank " + std::to_string(rank + 1) + " (default " +
                                       std::to_string(defaultWeight) + "%)").c_str(),
                                      &weight, 0, 100, "%d%%")) {
                    rule.rankWeight[rank] = (uint8_t) weight;
                    changed = true;
                }
            }
            if (ItemName(rule.itemId) == "Thunderbolt") {
                ImGui::TextUnformatted("Default balance: ranks 2-4 set to 0%, ranks 6-8 raised.");
                if (ImGui::SmallButton("Apply thunderbolt balance")) {
                    rule.rankWeight[0] = 100;
                    rule.rankWeight[1] = 0;
                    rule.rankWeight[2] = 0;
                    rule.rankWeight[3] = 0;
                    rule.rankWeight[4] = 0;
                    rule.rankWeight[5] = 50;
                    rule.rankWeight[6] = 75;
                    rule.rankWeight[7] = 100;
                    changed = true;
                }
            }
            int kartSeconds = rule.kartSeconds[0];
            if (DrawCompactSlider("Per-kart cooldown (0 = disabled, applies to every kart)",
                                  &kartSeconds, 0, 300, "%d s")) {
                for (uint8_t slot = 0; slot < SK::Net::kMaxPlayers; slot++) {
                    rule.kartSeconds[slot] = (uint16_t) kartSeconds;
                }
                changed = true;
            }
        }
    }
    if (changed) {
        net.SetItemRules(rules.data(), (uint8_t) rules.size());
    }
}

int DrawCharacterPicker(NetSession& net, int localCharacter, const bool disabled[kNumCharacters],
                        const uint8_t* takeoverSlots, const char* emptyMessage) {
    bool anyAvailable = false;
    for (int c = 0; c < kNumCharacters; c++) {
        anyAvailable |= !disabled[c];
    }
    if (!anyAvailable) {
        ImGui::TextDisabled("%s", emptyMessage);
        return localCharacter;
    }
    const TrackPreviewImage selectedPreview =
        LoadCharacterPreview(localCharacter, 64.0f * ImGui::GetIO().FontGlobalScale,
                             64.0f * ImGui::GetIO().FontGlobalScale);
    if (selectedPreview.texture != 0) {
        ImGui::Image(selectedPreview.texture, selectedPreview.size);
        ImGui::SameLine();
    }
    ImGui::Text("%s selected", kCharacters[localCharacter]);
    if (ImGui::Button("Choose character")) {
        ImGui::OpenPopup("Character tiles");
    }
    if (!ImGui::BeginPopup("Character tiles")) {
        return localCharacter;
    }
    const float tileWidth = 140.0f * ImGui::GetIO().FontGlobalScale;
    const float imageHeight = 96.0f * ImGui::GetIO().FontGlobalScale;
    const float tileHeight = imageHeight + ImGui::GetTextLineHeightWithSpacing() * 2.0f + 8.0f;
    if (ImGui::BeginTable("CharacterTiles", 4)) {
        for (int c = 0; c < kNumCharacters; c++) {
            if (!ImGui::TableNextColumn()) {
                continue;
            }
            const bool selected = c == localCharacter;
            const std::string label = std::string(kCharacters[c]) + (disabled[c] ? " [taken]" : "");
            ImGui::PushID(c);
            ImGui::BeginDisabled(disabled[c]);
            if (ImGui::Selectable("##character", selected, ImGuiSelectableFlags_NoAutoClosePopups,
                                  ImVec2(tileWidth, tileHeight))) {
                localCharacter = c;
                if (takeoverSlots == nullptr) {
                    if (net.SetCharacter((uint8_t) c)) {
                        CVarSetInteger("gMultiplayer.Character", c);
                        CVarSave();
                    }
                } else {
                    CVarSetInteger("gMultiplayer.Character", c);
                    CVarSave();
                }
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", disabled[c] ? "Taken by another player" : kCharacters[c]);
            }
            const ImVec2 tileMin = ImGui::GetItemRectMin();
            const ImVec2 tileMax = ImGui::GetItemRectMax();
            const TrackPreviewImage preview = LoadCharacterPreview(c, imageHeight, tileWidth);
            if (preview.texture != 0) {
                const float imageX = tileMin.x + (tileWidth - preview.size.x) * 0.5f;
                ImGui::GetWindowDrawList()->AddImage(
                    preview.texture, ImVec2(imageX, tileMin.y),
                    ImVec2(imageX + preview.size.x, tileMin.y + preview.size.y));
            }
            ImGui::GetWindowDrawList()->AddText(
                ImGui::GetFont(), ImGui::GetFontSize(),
                ImVec2(tileMin.x, tileMin.y + imageHeight), ImGui::GetColorU32(ImGuiCol_Text),
                label.c_str(), label.c_str() + label.size(), tileWidth);
            if (selected) {
                ImGui::GetWindowDrawList()->AddRect(
                    tileMin, tileMax, ImGui::GetColorU32(ImGuiCol_ButtonActive), 0.0f, 0,
                    3.0f * ImGui::GetIO().FontGlobalScale);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndPopup();
    return localCharacter;
}

void DrawSessionWidgets(WidgetInfo& info) {
    NetSession& net = NetSession::Instance();
    const float contentWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    ImGuiIO& io = ImGui::GetIO();
    ImGui::PushItemWidth(250.0f * io.FontGlobalScale);
    LoadPersistentFields();

    static Role sPrevRole = Role::Offline;
    static bool sCharRestored = false;
    static bool sGpRestored = false;
    if (net.GetRole() == Role::Offline) {
        sPrevRole = Role::Offline;
        sCharRestored = false;
        sGpRestored = false;
    }

    if (net.GetRole() == Role::Offline) {
        ImGui::Text("Client version: %s", SPAGHETTI_VERSION);
        ImGui::TextUnformatted("Server version: not connected");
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
        ImGui::Text("Client version: %s", SPAGHETTI_VERSION);
        ImGui::Text("Server version: %s",
                    net.GetRole() == Role::Host ? SPAGHETTI_VERSION : net.ServerVersion());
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
        const float rosterPortraitSize = 40.0f * ImGui::GetIO().FontGlobalScale;
        for (uint8_t i = 0; i < kMaxPlayers; i++) {
            const auto& slot = net.Slot(i);
            if (!slot.used) {
                continue;
            }
            if (i == localSlot) {
                localCharacter = slot.character;
            }
            const TrackPreviewImage portrait = LoadCharacterPreview(slot.character, rosterPortraitSize, rosterPortraitSize);
            if (portrait.texture != 0) {
                ImGui::Image(portrait.texture, portrait.size);
                ImGui::SameLine();
            } else {
                ImGui::Text("  ");
                ImGui::SameLine();
            }
            ImGui::Text("%s - %s%s", slot.name, CharacterName(slot.character),
                        i == localSlot ? "  (you)" : "");
        }
        ImGui::TextUnformatted(net.StatusMessage());

        if (net.IsSpectator()) {
            bool disabled[kNumCharacters];
            uint8_t takeoverSlots[kNumCharacters];
            for (int c = 0; c < kNumCharacters; c++) {
                disabled[c] = true;
                takeoverSlots[c] = SK::Net::kNoSlot;
            }
            for (uint8_t i = 0; i < kMaxPlayers; i++) {
                const auto& slot = net.Slot(i);
                if (!slot.used && slot.takeable && slot.character < kNumCharacters &&
                    takeoverSlots[slot.character] == SK::Net::kNoSlot) {
                    takeoverSlots[slot.character] = i;
                    disabled[slot.character] = false;
                }
            }
            int displayCharacter = (int) CVarGetInteger("gMultiplayer.Character", -1);
            if (displayCharacter < 0 || displayCharacter >= kNumCharacters || disabled[displayCharacter]) {
                displayCharacter = kNumCharacters;
                for (int c = 0; c < kNumCharacters; c++) {
                    if (!disabled[c]) {
                        displayCharacter = c;
                        break;
                    }
                }
            }
            if (displayCharacter < kNumCharacters) {
                ImGui::TextUnformatted("Optional character selection:");
                displayCharacter = DrawCharacterPicker(net, displayCharacter, disabled, takeoverSlots,
                                                       "No karts available right now");
                if (takeoverSlots[displayCharacter] != SK::Net::kNoSlot &&
                    ImGui::Button("Rejoin race")) {
                    net.RequestTakeover(takeoverSlots[displayCharacter]);
                }
            } else {
                ImGui::TextDisabled("No karts available right now");
            }
        } else if (net.GetState() == SessionState::Lobby || net.BattleResultHold()) {
            // Restore the remembered character once per session, unless another
            // player already claimed it (host picks defaults on join).
            if (net.GetRole() != sPrevRole) {
                sPrevRole = net.GetRole();
                sCharRestored = false;
            }
            if (!sCharRestored) {
                sCharRestored = true;
                // Clients request their saved character in HandleWelcome after
                // the host assigns the slot. The host still restores its own pick
                // here; doing both on clients would duplicate the rejoin request.
                if (net.GetRole() == Role::Host) {
                    const int saved = (int) CVarGetInteger("gMultiplayer.Character", -1);
                    if (saved >= 0 && saved < kNumCharacters &&
                        !net.IsCharacterTaken((uint8_t) saved, localSlot)) {
                        net.SetCharacter((uint8_t) saved);
                    }
                    if (NetBattleDebugEnabled()) {
                        char line[160];
                        snprintf(line, sizeof(line), "Lobby restore savedCharacter=%d slot0Character=%d",
                                 saved, net.Slot(0).character);
                        NetBattleLog(line);
                    }
                }
            }
            // Character tiles: entries other players hold stay disabled, and the
            // lobby keeps its single-choice character selection.
            bool taken[kNumCharacters];
            for (int c = 0; c < kNumCharacters; c++) {
                taken[c] = net.IsCharacterTaken((uint8_t) c, localSlot);
            }
            DrawCharacterPicker(net, localCharacter, taken, nullptr, "All characters are taken");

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
                if (DrawCompactSlider("CPU opponents", &cpus, 0, freeRows > 0 ? freeRows : 0, "%d")) {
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
                DrawItemRuleControls(net);
            } else {
                ImGui::Text("CPU opponents: %d", net.CpuCount());
                ImGui::Text("CC speed: %d CC%s", (int) net.CcSpeed(),
                            net.CcSpeed() > 150.0f ? " [experimental]" : "");
            }

            // Grand Prix map list: host preserves selection order up to kMaxGpTracks.
            // Guests get the frozen sequence with GpStart, so it is host-only UI here.
            if (net.GetRole() == Role::Host) {
                static std::vector<uint32_t> sGpTracks;
                if (!sGpRestored) {
                    sGpRestored = true;
                    sGpTracks = LoadGpTrackList();
                    net.SetLobbyGpTracks(sGpTracks);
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
                const float previewHeight = std::max(32.0f, ImGui::GetFontSize() * 2.5f);
                const float previewMaxWidth = std::max(32.0f, contentWidth * 0.20f);
                // Iterate by index and break after the first removal: erasing shifts
                // every later entry down into the slot still being visited, so the
                // old loop skipped a row and drew ImGui::PopID without its PushID.
                for (size_t i = 0; i < sGpTracks.size(); i++) {
                    ImGui::PushID((int) i);
                    std::string trackLabel = TrackNameForHash(sGpTracks[i]);
                    if (IsBattleArenaHash(sGpTracks[i])) {
                        trackLabel += " [battle]";
                    }
                    char rowLabel[128];
                    snprintf(rowLabel, sizeof(rowLabel), "%d. %s", (int) i + 1, trackLabel.c_str());
                    const float previewWidth = DrawTrackPreview(FindTrackInfo(sGpTracks[i]), previewHeight, nullptr,
                                                                previewMaxWidth);
                    if (previewWidth > 0.0f) {
                        ImGui::SameLine();
                    }
                    ImGui::TextUnformatted(rowLabel);
                    ImGui::SameLine();
                    ImGui::BeginDisabled(i == 0);
                    if (ImGui::SmallButton("Up")) {
                        std::swap(sGpTracks[i - 1], sGpTracks[i]);
                        SaveGpTrackList(sGpTracks);
                        net.SetLobbyGpTracks(sGpTracks);
                        ImGui::EndDisabled();
                        ImGui::PopID();
                        break;
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    ImGui::BeginDisabled(i + 1 >= sGpTracks.size());
                    if (ImGui::SmallButton("Down")) {
                        std::swap(sGpTracks[i], sGpTracks[i + 1]);
                        SaveGpTrackList(sGpTracks);
                        net.SetLobbyGpTracks(sGpTracks);
                        ImGui::EndDisabled();
                        ImGui::PopID();
                        break;
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::SmallButton("X")) {
                        sGpTracks.erase(sGpTracks.begin() + i);
                        SaveGpTrackList(sGpTracks);
                        net.SetLobbyGpTracks(sGpTracks);
                        ImGui::PopID();
                        break;
                    }
                    ImGui::PopID();
                }
                {
                    if (ImGui::Button("Add tracks")) {
                        ImGui::OpenPopup("Track tiles");
                    }
                    if (ImGui::BeginPopup("Track tiles")) {
                        std::vector<const TrackInfo*> choices;
                        for (const TrackInfo* info : gTrackRegistry.GetAllInfo()) {
                            if (info && info->ResourceName != "mk:podium_ceremony") {
                                choices.push_back(info);
                            }
                        }
                        std::sort(choices.begin(), choices.end(), [](const TrackInfo* a, const TrackInfo* b) {
                            return a->Name < b->Name;
                        });
                        const float tileWidth = 180.0f * ImGui::GetIO().FontGlobalScale;
                        const float imageHeight = 100.0f * ImGui::GetIO().FontGlobalScale;
                        const float tileHeight = imageHeight + ImGui::GetTextLineHeightWithSpacing() * 2.0f + 8.0f;
                        const int columns = 4;
                        if (ImGui::BeginTable("TrackTiles", columns)) {
                            for (const TrackInfo* info : choices) {
                                if (!ImGui::TableNextColumn()) {
                                    continue;
                                }
                                const uint32_t hash = Fnv1a(info->ResourceName.c_str());
                                const bool selected = std::find(sGpTracks.begin(), sGpTracks.end(), hash) != sGpTracks.end();
                                const std::string label = info->Name + (info->Battle ? " [battle]" : "");
                                ImGui::PushID(info->ResourceName.c_str());
                                ImGui::BeginDisabled(!selected && (int) sGpTracks.size() >= kMaxGpTracks);
                                if (ImGui::Selectable("##tile", selected, ImGuiSelectableFlags_NoAutoClosePopups,
                                                      ImVec2(tileWidth, tileHeight))) {
                                    bool changed = false;
                                    if (selected) {
                                        sGpTracks.erase(std::remove(sGpTracks.begin(), sGpTracks.end(), hash), sGpTracks.end());
                                        changed = true;
                                    } else if ((int) sGpTracks.size() < kMaxGpTracks &&
                                               std::find(sGpTracks.begin(), sGpTracks.end(), hash) == sGpTracks.end()) {
                                        sGpTracks.push_back(hash);
                                        changed = true;
                                    }
                                    if (changed) {
                                        SaveGpTrackList(sGpTracks);
                                        net.SetLobbyGpTracks(sGpTracks);
                                    }
                                }
                                ImGui::EndDisabled();
                                if (ImGui::IsItemHovered()) {
                                    ImGui::SetTooltip("%s", info->Name.c_str());
                                }
                                const ImVec2 tileMin = ImGui::GetItemRectMin();
                                const ImVec2 tileMax = ImGui::GetItemRectMax();
                                const TrackPreviewImage preview = LoadTrackPreview(info, imageHeight, tileWidth);
                                if (preview.texture != 0) {
                                    ImGui::GetWindowDrawList()->AddImage(
                                        preview.texture, tileMin,
                                        ImVec2(tileMin.x + preview.size.x, tileMin.y + preview.size.y));
                                }
                                ImGui::GetWindowDrawList()->AddText(
                                    ImGui::GetFont(), ImGui::GetFontSize(),
                                    ImVec2(tileMin.x, tileMin.y + imageHeight), ImGui::GetColorU32(ImGuiCol_Text),
                                    label.c_str(), label.c_str() + label.size(), tileWidth);
                                if (selected) {
                                    const float borderWidth = 3.0f * ImGui::GetIO().FontGlobalScale;
                                    ImGui::GetWindowDrawList()->AddRect(
                                        tileMin, tileMax, ImGui::GetColorU32(ImGuiCol_ButtonActive), 0.0f, 0,
                                        borderWidth);
                                }
                                ImGui::PopID();
                            }
                            ImGui::EndTable();
                        }
                        ImGui::EndPopup();
                    }
                }
                int resultSecs = net.GpResultSeconds();
                if (DrawCompactSlider("Results display time", &resultSecs, 1, 60, "%d s")) {
                    net.SetGpResultSeconds((uint16_t) resultSecs);
                    CVarSetInteger("gMultiplayer.ResultSeconds", resultSecs);
                    CVarSave();
                }
                // Normal races keep the finish-line window. Battle entries use
                // this independent match clock instead.
                int closeSecs = net.GpCloseSeconds();
                if (DrawCompactSlider("Finish-line timer", &closeSecs, 30, 300, "%d s")) {
                    net.SetGpCloseSeconds((uint16_t) closeSecs);
                    CVarSetInteger("gMultiplayer.GpCloseSeconds", closeSecs);
                    CVarSave();
                }
                int battleSecs = net.BattleSeconds();
                if (DrawCompactSlider("Battle timer", &battleSecs, 30, 600, "%d s")) {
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
            } else {
                const auto& tracks = net.LobbyGpTracks();
                if (!tracks.empty()) {
                    ImGui::SeparatorText("Host Grand Prix maps");
                    for (size_t i = 0; i < tracks.size(); i++) {
                        std::string trackLabel = TrackNameForHash(tracks[i]);
                        if (IsBattleArenaHash(tracks[i])) {
                            trackLabel += " [battle]";
                        }
                        ImGui::Text("%zu. %s", i + 1, trackLabel.c_str());
                    }
                } else {
                    ImGui::TextUnformatted("Host has not selected Grand Prix maps yet");
                }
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
