#include "RandomItemTable.h"
#include "defines.h"
#include "port/Game.h"

#include <algorithm>
#include <unordered_set>

extern "C" {
#include "racing/math_util.h"
}

RandomItemTable::RandomItemTable() {
    mDistanceEnabled = false;
}

bool RandomItemTable::Add(const std::string& resourceName, uint32_t rank, uint32_t weight, float distance) {
    const ItemInfo* info = gItemRegistry.GetInfo(resourceName);
    if (!info) {
        printf("[ItemTables] Failed to add %s to table,\n  item name passed into resourceName does not exist!\n", resourceName.c_str());
        return false;
    }

    if (rank >= mTable.size()) {
        if (rank >= NUM_PLAYERS) {
            printf("[ItemTables] Failed to add item table, rank value too high!\n");
            return false;
        }
        mTable.resize(rank + 1);
    }

    // Check if already exists
    for (const ItemEntry& entry : mTable[rank]) {
        if (entry.Id == info->Id) {
            printf("[ItemTables] %s already exists for this rank, skipping...\n", resourceName.c_str());
            return false;
        }
    }

    mTable[rank].push_back(ItemEntry{info->Id, weight, distance});

    return true;
}

uint8_t RandomItemTable::Roll(uint32_t rank) const {
    return RollWithOverrides(rank, {});
}

std::vector<RandomItemTable::ItemEntry> RandomItemTable::FilteredItems(
    uint32_t rank, const std::vector<std::pair<uint8_t, uint32_t>>& weightOverrides) const {
    std::vector<ItemEntry> itemList;
    if (rank >= mTable.size()) {
        return itemList;
    }

    // Work on a copy so custom rules never mutate the registered defaults.
    // Zero-weight overrides (including Bans) remove an item before selection;
    // a zero override always wins over any later override for the same item.
    // ITEM_NONE is never a real reward, even if a table contains it.
    itemList = mTable.at(rank);
    itemList.erase(std::remove_if(itemList.begin(), itemList.end(),
                                  [](const ItemEntry& entry) { return entry.Id == ITEM_NONE; }),
                   itemList.end());
    std::unordered_set<uint32_t> excludedItems;
    for (const auto& override : weightOverrides) {
        if (override.first == ITEM_NONE) {
            continue;
        }
        if (override.second == 0) {
            excludedItems.insert(override.first);
            itemList.erase(std::remove_if(itemList.begin(), itemList.end(),
                                          [&](const ItemEntry& entry) { return entry.Id == override.first; }),
                           itemList.end());
            continue;
        }
        if (excludedItems.count(override.first) != 0) {
            continue;
        }
        bool found = false;
        for (ItemEntry& entry : itemList) {
            if (entry.Id == override.first) {
                entry.Weight = override.second;
                found = true;
                break;
            }
        }
        if (!found && !IsBlacklisted(override.first)) {
            itemList.push_back(ItemEntry{override.first, override.second, 0.0f});
        }
    }

    itemList.erase(std::remove_if(itemList.begin(), itemList.end(),
                                  [&](const ItemEntry& entry) {
                                      return entry.Id == ITEM_NONE || IsBlacklisted(entry.Id) || entry.Weight == 0;
                                  }),
                   itemList.end());
    return itemList;
}

std::vector<uint8_t> RandomItemTable::EligibleItems(
    uint32_t rank, const std::vector<std::pair<uint8_t, uint32_t>>& weightOverrides) const {
    const auto entries = FilteredItems(rank, weightOverrides);
    std::vector<uint8_t> ids;
    ids.reserve(entries.size());
    for (const ItemEntry& entry : entries) {
        ids.push_back(static_cast<uint8_t>(entry.Id));
    }
    return ids;
}

uint8_t RandomItemTable::RollWithOverrides(
    uint32_t rank, const std::vector<std::pair<uint8_t, uint32_t>>& weightOverrides) const {
    if (rank >= mTable.size()) {
        printf("[ItemTables] [Roll] Invalid rank input %d. Giving player a none item\n", rank);
        return ITEM_NONE;
    }

    const auto itemList = FilteredItems(rank, weightOverrides);
    uint32_t totalWeight = 0;
    for (const ItemEntry& entry : itemList) {
        totalWeight += entry.Weight;
    }
    if (totalWeight == 0) {
        printf("[ItemTables] [Roll] No items to give out for this rank. Giving player a none item\n");
        return ITEM_NONE;
    }

    // random_int includes its upper bound, giving exactly totalWeight outcomes.
    const uint32_t rand = random_int(totalWeight - 1);
    uint32_t accumulated = 0;
    for (const ItemEntry& entry : itemList) {
        accumulated += entry.Weight;
        if (rand < accumulated) {
            return static_cast<uint8_t>(entry.Id);
        }
    }

    printf("[ItemTables] [Roll] Reached unreachable code\n");
    [[unlikely]] return ITEM_NONE;
}

uint32_t RandomItemTable::DropPercent(uint8_t itemId, uint32_t rank) const {
    if (rank >= mTable.size()) {
        return 0;
    }
    uint32_t totalWeight = 0;
    uint32_t itemWeight = 0;
    for (const ItemEntry& entry : mTable.at(rank)) {
        if (entry.Id == ITEM_NONE || IsBlacklisted(entry.Id)) {
            continue;
        }
        totalWeight += entry.Weight;
        if (entry.Id == itemId) {
            itemWeight += entry.Weight;
        }
    }
    if (totalWeight == 0 || itemWeight == 0) {
        return 0;
    }
    return std::min<uint32_t>(100, (itemWeight * 100 + totalWeight / 2) / totalWeight);
}

void RandomItemTable::Blacklist(const std::string& resourceName) {
    const ItemInfo* info = gItemRegistry.GetInfo(resourceName);
    if (!info) {
        return;
    }

    mBlacklist.insert(info->Id);
}

bool RandomItemTable::IsBlacklisted(uint32_t itemId) const {
    //return mBlacklist.contains(itemId);
    return mBlacklist.find(itemId) != mBlacklist.end();
}

void RandomItemTable::ClearBlacklist() {
    mBlacklist.clear();
}
