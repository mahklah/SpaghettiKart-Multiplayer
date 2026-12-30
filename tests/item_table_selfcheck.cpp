// Standalone self-check for the real RandomItemTable implementation.
// The production headers are made lightweight; game-only dependencies are
// skipped here and replaced with the minimal registry/RNG surface they need.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#define DEFINES_H
#define _GAME_H
#define MATH_UTIL_H

#include "../src/engine/RandomItemTable.h"

struct ItemInfo {
    uint32_t Id;
    std::string ResourceName;
    std::string Name;
};

template<typename T>
struct Registry {
    std::unordered_map<std::string, T> values;
    uint32_t nextId = 0;

    void Add(T& info, std::nullptr_t) {
        info.Id = nextId++;
        values[info.ResourceName] = info;
    }

    const T* GetInfo(const std::string& resourceName) const {
        const auto it = values.find(resourceName);
        return it == values.end() ? nullptr : &it->second;
    }
};

Registry<ItemInfo> gItemRegistry;

extern "C" uint16_t random_int(uint16_t arg0) {
    (void) arg0;
    return 0;
}

#define ITEM_NONE 0
#define NUM_PLAYERS 8

#include "../src/engine/RandomItemTable.cpp"

static void AddItem(const char* resourceName, const char* name) {
    ItemInfo info{};
    info.ResourceName = resourceName;
    info.Name = name;
    gItemRegistry.Add(info, nullptr);
}

int main() {
    AddItem("test:none", "None");
    AddItem("test:a", "A");
    AddItem("test:b", "B");
    AddItem("test:c", "C");

    RandomItemTable table;
    assert(table.Add("test:none", 0, 100, 0.0f));
    assert(table.Add("test:a", 0, 1, 0.0f));
    assert(table.Add("test:b", 0, 1, 0.0f));
    assert(table.Add("test:c", 0, 1, 0.0f));

    // A zero-weight override removes A before selection; B's positive override
    // remains eligible and is selected by the deterministic zero RNG.
    const auto eligible = table.EligibleItems(0, {{1, 0}, {2, 100}});
    assert(eligible.size() == 2);
    assert(eligible[0] == 2);
    assert(eligible[1] == 3);
    assert(table.RollWithOverrides(0, {{1, 0}, {2, 100}}) == 2);

    // The registered table is copied, not permanently changed by overrides.
    assert(table.Roll(0) == 1);

    // A later positive override cannot resurrect an excluded item.
    assert(table.RollWithOverrides(0, {{1, 0}, {1, 100}}) == 2);

    // ITEM_NONE is absent from reward percentages and cannot be reintroduced by an override.
    assert(table.DropPercent(0, 0) == 0);
    assert(table.DropPercent(1, 0) == 33);
    assert(table.RollWithOverrides(0, {{0, 100}, {1, 0}, {2, 0}, {3, 0}}) == 0);

    std::puts("item table filtering ok");
    return 0;
}
