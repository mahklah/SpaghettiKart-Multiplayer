#pragma once

#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

/**
 * Uses weighted random picking
 * 
 * This allows stock game to work identically
 * while allowing mods to add items which equalizes
 * the stock items without requiring addition chance editing
 */

class RandomItemTable {
public:
    RandomItemTable();
    bool Add(const std::string& resourceName, uint32_t rank, uint32_t weight, float distance);
    uint8_t Roll(uint32_t rank) const;
    // Custom rules replace an item's weight, or add it when absent. Items without
    // an override keep their normal weight; 100% is a weight, not a guarantee.
    uint8_t RollWithOverrides(uint32_t rank, const std::vector<std::pair<uint8_t, uint32_t>>& weightOverrides) const;
    std::vector<uint8_t> EligibleItems(uint32_t rank,
                                       const std::vector<std::pair<uint8_t, uint32_t>>& weightOverrides) const;
    uint32_t DropPercent(uint8_t itemId, uint32_t rank) const;
    void Blacklist(const std::string& resourceName);
    bool IsBlacklisted(uint32_t id) const;
    void ClearBlacklist();
protected:
    bool mDistanceEnabled;
    struct ItemEntry {
        uint32_t Id;
        uint32_t Weight;
        float Distance;
    };

    // Rank         index        item_id,   chance
    std::vector<std::vector<ItemEntry>> mTable;
    std::unordered_set<uint32_t> mBlacklist;

private:
    std::vector<ItemEntry> FilteredItems(uint32_t rank,
                                         const std::vector<std::pair<uint8_t, uint32_t>>& weightOverrides) const;
};
