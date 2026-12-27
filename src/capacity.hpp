#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

namespace buckme {

constexpr int64_t maximum = std::numeric_limits<int32_t>::max();
constexpr int64_t minimum = 1;
constexpr uint32_t cash = 0x7C407083;
constexpr uint32_t checking = 0x545AA73A;

struct SlotDefinition {
    uint32_t id;
    int64_t vanilla;
    bool storyTier;
};

// Checking pathset order. The four chapter increments are $15k, $85k,
// $400k and $1.5m. Prefer a story tier for the extra room when one is active.
constexpr std::array definitions{
    SlotDefinition{0x5A709045,     5'000, true},
    SlotDefinition{0x006854CF,    15'000, true},
    SlotDefinition{0x937A1270,     5'000, false},
    SlotDefinition{0x81CC2559,    85'000, true},
    SlotDefinition{0x9E5F7B71,   400'000, true},
    SlotDefinition{0x33AFF5CF, 1'500'000, true},
    SlotDefinition{0x3F3827B5,   100'000, false},
    SlotDefinition{0x8CB0EE3F,        -1, false},
};
constexpr size_t slotCount = definitions.size();

constexpr size_t FindSlot(uint32_t id) noexcept {
    for (size_t i = 0; i < slotCount; ++i) {
        if (definitions[i].id == id) {
            return i;
        }
    }
    return slotCount;
}

struct AccountSlot {
    int64_t currentCap;
    int64_t balance;
    int64_t room;
    bool active;
};
using AccountSlots = std::array<AccountSlot, slotCount>;

struct Plan {
    std::array<int64_t, slotCount> caps;
    int64_t balance;
    int64_t available;
    uint32_t receivingSlot;
};

inline bool MakePlan(const AccountSlots& slots, int64_t target, Plan& plan) noexcept {
    plan = {};
    if (target < minimum || target > maximum) {
        return false;
    }

    int64_t allocated = 0;
    size_t receiving = slotCount;
    size_t fallback = slotCount;
    for (size_t i = 0; i < slotCount; ++i) {
        const auto& slot = slots[i];
        const auto& def = definitions[i];
        plan.caps[i] = slot.currentCap;
        if (slot.balance < 0 || slot.balance > maximum) {
            return false;
        }
        plan.balance += slot.balance;
        if (!slot.active) {
            // A profile may have cash in a slot that currently gives no deposit route.
            // Keep enough capacity for the stored funds and account for that balance.
            if (def.vanilla >= 0) {
                plan.caps[i] = std::max(def.vanilla, slot.balance);
            }
            allocated += slot.balance;
            continue;
        }
        if (def.vanilla == -1 && slot.currentCap == -1 && slot.room == 0) {
            allocated += slot.balance;
            continue;
        }
        if (slot.currentCap < 0 || slot.currentCap > maximum ||
            slot.room != std::max<int64_t>(0, slot.currentCap - slot.balance)) {
            return false;
        }
        if (def.storyTier) {
            receiving = i;
        } else {
            fallback = i;
        }
        plan.caps[i] = slot.balance;
        allocated += slot.balance;
    }

    if (receiving == slotCount) {
        receiving = fallback;
    }
    if (receiving == slotCount || plan.balance > maximum || allocated > maximum) {
        return false;
    }
    plan.receivingSlot = definitions[receiving].id;
    int64_t left = std::max<int64_t>(0, target - allocated);
    for (size_t i = 0; i < slotCount; ++i) {
        if (slots[i].active && definitions[i].vanilla >= 0) {
            const int64_t reserved = std::min(left, std::max<int64_t>(
                0, definitions[i].vanilla - plan.caps[i]));
            plan.caps[i] += reserved;
            left -= reserved;
        }
    }
    plan.caps[receiving] += left;

    for (size_t i = 0; i < slotCount; ++i) {
        if (slots[i].active) {
            plan.available += std::max<int64_t>(0, plan.caps[i] - slots[i].balance);
        }
    }
    return plan.available == std::max<int64_t>(0, target - plan.balance);
}

}  // namespace buckme
