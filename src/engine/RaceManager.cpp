#include "RaceManager.h"

#include <algorithm>
#include <memory>

#include "AllActors.h"
#include "World.h"
#include "port/Game.h"
#include "engine/editor/Editor.h"
#include "engine/editor/SceneManager.h"
#include "engine/RandomItemTable.h"
#include "engine/network/NetPuppet.h"
#include "engine/network/NetSession.h" // GpActive()
#include "racing/math_util.h"
#include "racing/race_logic.h" // NetplaySessionActive

extern "C" {
#include "racing/render_courses.h"
}

RaceManager::RaceManager(World& world) : WorldContext(world) {
}

std::unordered_map<uintptr_t, std::shared_ptr<Vtx>> mirroredVtxCache;

// Populates a collision mesh for mirror mode
extern "C" void add_triangle_to_collision_mesh(Vtx* vtx1, Vtx* vtx2, Vtx* vtx3, Vtx** outVtx1, Vtx** outVtx2, Vtx** outVtx3) {
    if (gIsMirrorMode != 0) {
        auto getOrCreateMirrored = [](Vtx* original) -> Vtx* {
            uintptr_t key = reinterpret_cast<uintptr_t>(original);
            
            auto it = mirroredVtxCache.find(key);
            if (it != mirroredVtxCache.end()) {
                return it->second.get();
            }

            auto newVtx = std::make_shared<Vtx>(*original);
            newVtx->v.ob[0] = -newVtx->v.ob[0];

            mirroredVtxCache[key] = newVtx;

            return newVtx.get();
        };

        Vtx* m1 = getOrCreateMirrored(vtx1);
        Vtx* m2 = getOrCreateMirrored(vtx2);
        Vtx* m3 = getOrCreateMirrored(vtx3);

        // don't invert winding here, already done in the gfx
        *outVtx1 = m1;
        *outVtx2 = m2;
        *outVtx3 = m3;

    } else {
        // Pas de miroir, on passe les originaux
        *outVtx1 = vtx1;
        *outVtx2 = vtx2;
        *outVtx3 = vtx3;
    }
}

void RaceManager::Load() {
    auto* track = GetWorld()->GetTrack();
    if (track) {
        mirroredVtxCache.clear();
        track->Load();
    } else {
        printf("[RaceManager] [Load] Track was nullptr\n");
    }
}

void RaceManager::PreInit() {
    // Ruleset options. FIXED multiplayer ruleset: a net race always spawns its
    // item boxes, whatever a machine's local toggle says - the boxes are the
    // shared item economy, not a single-player preference.
    if (CVarGetInteger("gDisableItemboxes", false) == true && !NetplaySessionActive()) {
        gPlaceItemBoxes = false;
    } else {
        gPlaceItemBoxes = true;
    }

    RaceManager::SetItemTables();
}

void RaceManager::BeginPlay() {
    auto track = WorldContext.GetTrack();

    if (track) {
        // Do not spawn finishline in credits or battle mode. And if bSpawnFinishline.
        if ((gGamestate != CREDITS_SEQUENCE) && (gModeSelection != BATTLE)) {
            if (track->bSpawnFinishline) {
                if (track->FinishlineSpawnPoint.has_value()) {
                    AFinishline* finishline = AFinishline::Spawn(track->FinishlineSpawnPoint.value(), IRotator(0, 0, 0));
                    finishline->bIsFinishline = true;
                } else {
                    AFinishline* finishline = AFinishline::Spawn();
                    finishline->bIsFinishline = true;
                }
            }
        }
        gEditor.AddLight("Sun", nullptr, D_800DC610[1].l->l.dir);

        track->BeginPlay();
    }
}

void RaceManager::PostInit() {
    // Ruleset options. FIXED multiplayer ruleset: the local gameplay toggles are
    // ignored while a net session is live so no machine races a different track
    // from its peers.
    if (CVarGetInteger("gAllThwompsAreMarty", false) == true && !NetplaySessionActive()) {
        for (auto& object : GetWorld()->Objects) {
            if (OThwomp* thwomp = dynamic_cast<OThwomp*>(object.get())) {
                gObjectList[thwomp->_objectIndex].unk_0D5 = OThwomp::States::JAILED; // Sets all the thwomp behaviour flags to marty
                thwomp->Behaviour = OThwomp::States::JAILED;
            }
        }
    }

    // Network races force gModeSelection = VERSUS (NetPuppet.cpp), and versus is
    // the only mode whose tracks spawn OBombKarts. Hosting a Grand Prix is still
    // an ordinary GP for the players, so drop them here - after track->BeginPlay
    // (the spawner) and before the first tick - rather than editing 16 tracks.
    if (NetplaySessionActive() && SK::Net::NetSession::Instance().GpActive()) {
        auto& objects = GetWorld()->Objects;
        objects.erase(std::remove_if(objects.begin(), objects.end(),
                                     [](const std::unique_ptr<OObject>& object) {
                                         return dynamic_cast<OBombKart*>(object.get()) != nullptr;
                                     }),
                      objects.end());
    }
    if (CVarGetInteger("gAllBombKartsChase", false) == true && !NetplaySessionActive()) {
        for (auto& object : GetWorld()->Objects) {
            if (OBombKart* kart = dynamic_cast<OBombKart*>(object.get())) {
                kart->Behaviour = OBombKart::States::CHASE;
            }
        }
    }

    if (CVarGetInteger("gGoFish", false) == true) {
        OTrophy::Spawn(FVector(0,0,0), OTrophy::TrophyType::GOLD, OTrophy::Behaviour::GO_FISH);
    }
}

void RaceManager::SetItemTables() {
    std::optional<std::string> humanTableName;
    std::optional<std::string> cpuTableName;

    switch(gModeSelection) {
        case GRAND_PRIX:
            // FIXED multiplayer ruleset: harder-CPU tables are local-only.
            if (CVarGetInteger("gHarderCPU", false) == true && !NetplaySessionActive()) {
                humanTableName = "mk:hard_cpu_grand_prix";
                cpuTableName = "mk:hard_cpu_grand_prix";
            } else { // normal gameplay
                humanTableName = "mk:human_grand_prix";
                cpuTableName = "mk:cpu_grand_prix";
            }
            break;
        case VERSUS:
            switch (gPlayerCountSelection1) {
                case TWO_PLAYERS_SELECTED:
                    humanTableName = "mk:versus_2p";
                    cpuTableName = "mk:versus_2p"; // Required for demo mode to work
                    break;
                case THREE_PLAYERS_SELECTED:
                    humanTableName = "mk:versus_3p";
                    cpuTableName = "mk:versus_3p";
                    break;
                case FOUR_PLAYERS_SELECTED:
                    humanTableName = "mk:versus_4p";
                    cpuTableName = "mk:versus_4p";
                    break;
            }
            // Netplay races run VERSUS with one local human
            // (gPlayerCountSelection1 == 1), which matches no stock versus
            // table: the roll fell through to ITEM_NONE and items vanished on
            // pickup. The field is 8 karts ranked like a GP race, so use the
            // GP distribution for both humans and CPU filler karts.
            if (!humanTableName.has_value() && NetplaySessionActive()) {
                humanTableName = "mk:human_grand_prix";
                cpuTableName = "mk:cpu_grand_prix";
            }
            break;
        case BATTLE:
            // v25 net Battle: CPU filler karts fight in the same battle too, so
            // they need the battle table as well (was human-only, leaving fillers
            // on a null table -> ITEM_NONE and no items).
            humanTableName = "mk:battle";
            cpuTableName = "mk:battle";
            break;
    }
    if (humanTableName.has_value()) {
        mHumanItemTable = gItemTableRegistry.Get(humanTableName.value());
    } else {
        mHumanItemTable = nullptr;
    }
    if (cpuTableName.has_value()) {
        mCPUItemTable = gItemTableRegistry.Get(cpuTableName.value());
    } else {
        mCPUItemTable = nullptr;
    }
    printf("[RaceManager] Selected human item probability table %s\n", humanTableName.value_or("none").c_str());
    printf("[RaceManager] Selected cpu item probability table %s\n", cpuTableName.value_or("none").c_str());
    if (NetBattleDebugEnabled()) {
        char line[192];
        snprintf(line, sizeof(line), "item tables mode=%d players=%d human=%s cpu=%s humanNull=%d cpuNull=%d",
                 (int) gModeSelection, (int) gPlayerCountSelection1, humanTableName.value_or("none").c_str(),
                 cpuTableName.value_or("none").c_str(), mHumanItemTable == nullptr ? 1 : 0,
                 mCPUItemTable == nullptr ? 1 : 0);
        NetBattleLog(line);
    }
}

namespace {
std::vector<std::pair<uint8_t, uint32_t>> ItemWeightOverrides(uint32_t rank, int32_t playerId) {
    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline || playerId < 0 || playerId >= (int32_t) SK::Net::kMaxPlayers ||
        rank >= SK::Net::kMaxPlayers) {
        return {};
    }

    const uint8_t slot = playerId == 0 ? net.LocalSlot()
                                       : (uint8_t) (playerId <= net.LocalSlot() ? playerId - 1 : playerId);
    std::vector<std::pair<uint8_t, uint32_t>> weightOverrides;
    for (uint8_t i = 0; i < net.ItemRuleCount(); ++i) {
        const SK::Net::ItemRule& rule = net.ItemRules()[i];
        const bool cooldownOpen = SK::Net::ItemCooldownOpen(
            net.ItemAwardTimeMs(rule.itemId, slot), net.CurrentItemTimeMs(), rule.kartSeconds[slot]);
        const uint32_t weight = rule.mode != (uint8_t) SK::Net::ItemRuleMode::Ban && cooldownOpen
                                    ? rule.rankWeight[rank]
                                    : 0;
        weightOverrides.emplace_back(rule.itemId, weight);
    }
    return weightOverrides;
}

int16_t RollItemForPlayer(RandomItemTable* table, uint32_t rank, int32_t playerId) {
    auto& net = SK::Net::NetSession::Instance();
    if (NetBattleDebugEnabled()) {
        char line[192];
        snprintf(line, sizeof(line), "item roll pid=%d rank=%u rules=%u table=%p", playerId, (unsigned) rank,
                 (unsigned) net.ItemRuleCount(), (void*) table);
        NetBattleLog(line);
    }
    if (net.GetRole() == SK::Net::Role::Offline || playerId < 0 || playerId >= (int32_t) SK::Net::kMaxPlayers) {
        return table->Roll(rank);
    }

    const uint8_t slot = playerId == 0 ? net.LocalSlot()
                                       : (uint8_t) (playerId <= net.LocalSlot() ? playerId - 1 : playerId);
    const uint8_t wireRank = rank < SK::Net::kMaxPlayers ? (uint8_t) rank : SK::Net::kNoRank;

    // Filter eligibility before selection. Banned, zero-percent, and cooling-down
    // items never enter the roll. The caller must also validate any forced grant.
    const auto weightOverrides = ItemWeightOverrides(rank, playerId);
    const int16_t rolled = table->RollWithOverrides(rank, weightOverrides);
    if (NetBattleDebugEnabled()) {
        char line[192];
        snprintf(line, sizeof(line), "item roll result pid=%d rank=%u rolled=%d slot=%d", playerId,
                 (unsigned) rank, (int) rolled, (int) slot);
        NetBattleLog(line);
    }
    if (rolled == ITEM_NONE) {
        return ITEM_NONE;
    }

    net.BroadcastItemAward((uint8_t) rolled, slot, wireRank);
    return rolled;
}
} // namespace

int RaceManager_ItemRuleAllowsItem(uint32_t rank, uint32_t playerId, uint8_t itemId) {
    if (itemId == ITEM_NONE || rank >= SK::Net::kMaxPlayers || playerId >= SK::Net::kMaxPlayers) {
        return 0;
    }

    auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline) {
        return 1;
    }

    const uint8_t slot = playerId == 0 ? net.LocalSlot()
                                       : (uint8_t) (playerId <= net.LocalSlot() ? playerId - 1 : playerId);
    const uint8_t wireRank = (uint8_t) rank;
    for (uint8_t i = 0; i < net.ItemRuleCount(); ++i) {
        const SK::Net::ItemRule& rule = net.ItemRules()[i];
        if (rule.itemId != itemId) {
            continue;
        }
        if (rule.mode == (uint8_t) SK::Net::ItemRuleMode::Ban || rule.rankWeight[wireRank] == 0 ||
            !SK::Net::ItemCooldownOpen(net.ItemAwardTimeMs(itemId, slot), net.CurrentItemTimeMs(),
                                       rule.kartSeconds[slot])) {
            return 0;
        }
    }
    return 1;
}

std::vector<uint8_t> RaceManager_EligibleItems(uint32_t rank, uint32_t playerId) {
    auto& raceManager = GetWorld()->GetRaceManager();
    RandomItemTable* table = raceManager.GetHumanItemTable();
    if (table == nullptr) {
        return {};
    }
    return table->EligibleItems(rank, ItemWeightOverrides(rank, (int32_t) playerId));
}

extern "C" uint8_t RaceManager_GetEligibleItems(uint32_t rank, uint32_t playerId, uint8_t* outItems,
                                                 uint8_t maxCount) {
    const auto items = RaceManager_EligibleItems(rank, playerId);
    if (outItems == nullptr || maxCount == 0) {
        return (uint8_t) items.size();
    }
    size_t count = items.size();
    if (count > maxCount) {
        count = maxCount;
    }
    for (size_t i = 0; i < count; ++i) {
        outItems[i] = items[i];
    }
    return (uint8_t) count;
}

extern "C" int16_t RaceManager_GetRandomHumanItem(uint32_t rank) {
    auto& raceManager = GetWorld()->GetRaceManager();

    auto* table = raceManager.GetHumanItemTable();
    if (nullptr == table) {
        printf("[RaceManager_GetRandomHumanItem] Item table nullptr, giving player a none item\n");
        return ITEM_NONE;
    }

    // The playerId-only compatibility API is used by Boo reward selection.
    // Offline behavior remains the ordinary table roll; multiplayer uses the
    // host rules and the host's local slot.
    const auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline) {
        return table->Roll(rank);
    }
    return RollItemForPlayer(table, rank, 0);
}

extern "C" int16_t RaceManager_GetRandomHumanItemForPlayer(uint32_t rank, uint32_t playerId) {
    auto& raceManager = GetWorld()->GetRaceManager();
    auto* table = raceManager.GetHumanItemTable();
    if (table == nullptr) {
        return ITEM_NONE;
    }

    // Forced grants are validated by the item-window caller; this API also accepts
    // CPU IDs beyond the four-entry playerHUD array.
    return RollItemForPlayer(table, rank, (int32_t) playerId);
}

extern "C" int16_t RaceManager_GetRandomCPUItem(uint32_t rank, int32_t playerId) {
    auto& raceManager = GetWorld()->GetRaceManager();
    auto* table = raceManager.GetCPUItemTable();
    if (nullptr == table) {
        printf("[RaceManager_GetRandomCPUItem] Item table nullptr, giving player a none item\n");
        return ITEM_NONE;
    }

    // CPU item selection must obey the same host rules as human item boxes.
    // Offline retains the ordinary table roll.
    const auto& net = SK::Net::NetSession::Instance();
    if (net.GetRole() == SK::Net::Role::Offline) {
        return table->Roll(rank);
    }
    return RollItemForPlayer(table, rank, playerId);
}
