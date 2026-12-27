#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string_view>

#include <vise.h>
#include "capacity.hpp"

namespace {
using namespace buckme;
using Address = uintptr_t;

constexpr DWORD gameTimestamp = 0x6AF783D4;
constexpr uint64_t gameSize = 0x0B06D000;
constexpr Address catalogGlobal = 0x0ABB75A0;
constexpr Address localInventoryRva = 0x02EDE700;
constexpr Address pathsetRva = 0x03338D40;
constexpr Address inventoryReadyRva = 0x00129270;
constexpr Address findSlotsRva = 0x008F8C70;
constexpr Address findHeldRva = 0x02EC22C0;
constexpr Address quantityRva = 0x00B1EF00;
constexpr Address itemMaxRva = 0x01729700;
constexpr Address freeRva = 0x04D9C130;
constexpr uint64_t currentThreadNative = 0x9410969FAAADA3CBull;
constexpr int64_t probeAmount = maximum + 1;

struct CashLimit {
    int64_t cap;
    uint32_t slot;
    uint32_t flags;
};
static_assert(sizeof(CashLimit) == 16);

struct SlotResult {
    uint64_t key[2];
    unsigned char reserved[16];
    int64_t amount;
    uint64_t reserved2;
    uint32_t slot;
    uint32_t reserved3;
};
static_assert(sizeof(SlotResult) == 0x38);
static_assert(offsetof(SlotResult, amount) == 0x20);
static_assert(offsetof(SlotResult, slot) == 0x30);

struct alignas(16) SlotList {
    uint32_t capacity = 4;
    uint32_t count = 0;
    SlotResult* entries = own;
    SlotResult own[4]{};
};
static_assert(offsetof(SlotList, own) == 0x10);

using FindSlots = uint8_t (*)(Address, uint32_t, int64_t, SlotList*, const void*, void*);
using GetInventory = Address (*)();
using ReadPathset = const void* (*)(uint32_t);
using InventoryReady = uint8_t (*)(uint32_t, Address);
using Quantity = int64_t (*)(Address, uint32_t, uint32_t);
using ReadItemMax = int32_t (*)(uint32_t, uint32_t, uint32_t);
using GameFree = void (*)(void*);

struct State {
    const vise_host_api_v1* host;
    vise_handle_t tick;
    Address image;
    int64_t setting;
    ULONGLONG nextTick;
    Address reportedInventory;
    uint32_t reportedTier;
    int64_t reportedCap;
    bool reportedMismatch;
    bool disabled;
};
State state{};

constexpr vise_str_view_t View(const char* value) noexcept {
    return {value, std::char_traits<char>::length(value)};
}

void Log(vise_log_level_t level, const char* message) noexcept {
    state.host->log(state.host->ctx, level, View(message));
}

template<class T>
bool Read(Address address, T& value) noexcept {
    SIZE_T read = 0;
    return address >= 0x10000 &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                             &value, sizeof(value), &read) && read == sizeof(value);
}

template<class T>
T Function(Address rva) noexcept {
    return reinterpret_cast<T>(state.image + rva);
}

template<size_t N>
bool BytesMatch(Address image, Address rva, const char (&expected)[N]) noexcept {
    std::array<char, N - 1> bytes{};
    return Read(image + rva, bytes) && std::memcmp(bytes.data(), expected, bytes.size()) == 0;
}

bool CheckImage(Address image) noexcept {
    return BytesMatch(image, localInventoryRva, "\x48\x8B\x05\x31\x87\xC7\x07\x48") &&
           BytesMatch(image, pathsetRva, "\x56\x48\x8B\x05\x58\xE8\x87\x07") &&
           BytesMatch(image, inventoryReadyRva, "\x48\x89\xD0\x48\x85\xD2\x74\x0A") &&
           BytesMatch(image, findSlotsRva, "\x41\x57\x41\x56\x41\x54\x56\x57\x55\x53\x48\x81") &&
           BytesMatch(image, findHeldRva, "\x41\x57\x41\x56\x41\x54\x56\x57\x53\x48\x81\xEC") &&
           BytesMatch(image, quantityRva, "\x56\x57\x53\x48\x81\xEC\xA0") &&
           BytesMatch(image, itemMaxRva, "\x56\x57\x48\x83\xEC\x28\x89\xCF") &&
           BytesMatch(image, freeRva, "\xE9\x1B\x00\x00\x00\xCC\xCC\xCC") &&
           BytesMatch(image, 0x017297C7, "\x48\x8B\x01\x48\x83\xC4\x20\x5E\xC3");
}

int64_t ReadSetting() noexcept {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&state), &module)) {
        return maximum;
    }
    wchar_t path[32768]{};
    DWORD length = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path) - 1) {
        return maximum;
    }
    auto* extension = std::wcsrchr(path, L'.');
    if (!extension) {
        return maximum;
    }
    if (wcscpy_s(extension, std::size(path) - static_cast<size_t>(extension - path), L".ini") != 0) {
        return maximum;
    }

    wchar_t value[48]{};
    if (GetPrivateProfileStringW(L"BuckMe", L"MaxBalance", L"2147483647", value,
                                 static_cast<DWORD>(std::size(value)), path) >= std::size(value) - 1) {
        Log(VISE_LOG_WARN, "BuckMe Capacity: invalid MaxBalance. Using 2147483647.");
        return maximum;
    }
    wchar_t* end = nullptr;
    errno = 0;
    const int64_t parsed = std::wcstoll(value, &end, 10);
    if (end == value || *end != L'\0' || errno == ERANGE) {
        Log(VISE_LOG_WARN, "BuckMe Capacity: invalid MaxBalance. Using 2147483647.");
        return maximum;
    }
    if (parsed < minimum || parsed > maximum) {
        Log(VISE_LOG_WARN, "BuckMe Capacity: MaxBalance clamped to the supported range.");
    }
    return std::clamp(parsed, minimum, maximum);
}

bool ReadCap(uint32_t slot, int32_t& result) noexcept {
    __try {
        result = Function<ReadItemMax>(itemMaxRva)(cash, slot, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool FindCashLimits(std::array<Address, slotCount>& fields, AccountSlots& slots) noexcept {
    Address catalog = 0;
    Address rows = 0;
    uint16_t count = 0;
    if (!Read(state.image + catalogGlobal, catalog) ||
        !Read(catalog + 0x58, rows) || !Read(catalog + 0x60, count) ||
        !rows || !count) {
        return false;
    }

    constexpr size_t rowSize = 0x68;
    size_t low = 0;
    size_t high = count;
    while (low < high) {
        const auto mid = low + (high - low) / 2;
        uint32_t id = 0;
        if (!Read(rows + mid * rowSize, id)) {
            return false;
        }
        if (id < cash) {
            low = mid + 1;
        } else {
            high = mid;
        }
    }

    const Address row = rows + low * rowSize;
    uint32_t id = 0;
    uint32_t item = 0;
    Address limits = 0;
    uint16_t size = 0;
    if (low == count || !Read(row, id) || id != cash ||
        !Read(row + 0x10, item) || item != cash ||
        !Read(row + 0x48, limits) || (limits & 7) != 0 ||
        !Read(row + 0x50, size) || size != 24) {
        return false;
    }

    std::array<CashLimit, 24> table{};
    if (!Read(limits, table)) {
        return false;
    }
    size_t found = 0;
    for (size_t i = 0; i < table.size(); ++i) {
        const auto& entry = table[i];
        const auto index = FindSlot(entry.slot);
        if (index == slotCount) {
            continue;
        }
        if (fields[index] || entry.flags || entry.cap < -1 || entry.cap > maximum) {
            return false;
        }
        fields[index] = limits + i * sizeof(CashLimit);
        slots[index].currentCap = entry.cap;
        int32_t gameCap = 0;
        if (!ReadCap(entry.slot, gameCap) || gameCap != entry.cap) {
            return false;
        }
        ++found;
    }
    return found == slotCount;
}

bool ReadSlots(Address query, const void* path, bool held, AccountSlots& slots) noexcept {
    SlotList out;
    const auto find = Function<FindSlots>(held ? findHeldRva : findSlotsRva);
    bool found = false;
    __try {
        found = find(query, cash, probeAmount, &out, path, nullptr) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        state.disabled = true;
        Log(VISE_LOG_ERROR, "BuckMe Capacity: checking slot lookup faulted.");
        return false;
    }
    bool ok = (!out.count || found) && out.count <= 32 && out.count <= out.capacity &&
              (!out.count || out.entries);
    if (ok) {
        for (uint32_t i = 0; i < out.count; ++i) {
            SlotResult entry{};
            if (!Read(reinterpret_cast<Address>(out.entries + i), entry)) {
                ok = false;
                break;
            }
            if (entry.amount == 0 && !entry.slot) {
                continue;
            }
            const auto index = FindSlot(entry.slot);
            if (index == slotCount || entry.amount < 0 || entry.amount > maximum ||
                (held && entry.amount > 0 && (!entry.key[0] || !entry.key[1]))) {
                ok = false;
                break;
            }
            auto& slot = slots[index];
            if (held) {
                slot.balance += entry.amount;
            } else if (slot.active) {
                ok = false;
                break;
            } else {
                slot.active = true;
                slot.room = entry.amount;
            }
        }
    }
    if (out.entries && out.entries != out.own) {
        __try {
            Function<GameFree>(freeRva)(out.entries);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            state.disabled = true;
            return false;
        }
    }
    return ok;
}

bool ReplaceCap(Address address, int64_t from, int64_t to) noexcept {
    __try {
        return InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(address), to, from) == from;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ApplyPlan(Address query, const void* path, const std::array<Address, slotCount>& fields,
               const AccountSlots& slots, const Plan& plan) noexcept {
    std::array<bool, slotCount> changed{};
    bool ok = true;
    for (size_t i = 0; i < slotCount; ++i) {
        if (plan.caps[i] == slots[i].currentCap) {
            continue;
        }
        if (!ReplaceCap(fields[i], slots[i].currentCap, plan.caps[i])) {
            ok = false;
            break;
        }
        changed[i] = true;
    }

    if (ok && std::any_of(changed.begin(), changed.end(), [](bool value) { return value; })) {
        AccountSlots verified{};
        ok = ReadSlots(query, path, false, verified);
        for (size_t i = 0; ok && i < slotCount; ++i) {
            int32_t gameCap = 0;
            ok = slots[i].active == verified[i].active &&
                 verified[i].room == (slots[i].active ? std::max<int64_t>(0, plan.caps[i] - slots[i].balance) : 0) &&
                 ReadCap(definitions[i].id, gameCap) && gameCap == plan.caps[i];
        }
    }

    if (!ok) {
        for (size_t i = 0; i < slotCount; ++i) {
            if (changed[i] && !ReplaceCap(fields[i], plan.caps[i], slots[i].currentCap)) {
                state.disabled = true;
                Log(VISE_LOG_ERROR, "BuckMe Capacity: game changed the checking table during verification.");
            }
        }
    }
    return ok;
}

void UpdateAccount() noexcept {
    const Address inventory = Function<GetInventory>(localInventoryRva)();
    uint32_t id = 0;
    Address store = 0;
    Address query = 0;
    if (!Read(inventory + 0x0C, id) || !Read(inventory + 0x10, store) ||
        !Read(inventory + 0x198, query) || query < 0x10000 ||
        !Function<InventoryReady>(inventoryReadyRva)(id, store)) {
        return;
    }

    const auto* path = Function<ReadPathset>(pathsetRva)(checking);
    AccountSlots slots{};
    std::array<Address, slotCount> fields{};
    if (!path || !FindCashLimits(fields, slots) ||
        !ReadSlots(query, path, false, slots) || !ReadSlots(query, path, true, slots)) {
        return;
    }
    if (std::none_of(slots.begin(), slots.end(), [](const auto& slot) { return slot.active; })) {
        state.reportedInventory = 0;
        return;
    }

    const int64_t amount = Function<Quantity>(quantityRva)(inventory, cash, checking);
    Plan plan{};
    if (!MakePlan(slots, state.setting, plan) || plan.balance != amount ||
        !ApplyPlan(query, path, fields, slots, plan)) {
        if (!state.reportedMismatch) {
            Log(VISE_LOG_WARN, "BuckMe Capacity: checking slots or deposit room did not match. Retrying.");
            state.reportedMismatch = true;
        }
        return;
    }

    state.reportedMismatch = false;
    const auto cap = plan.balance + plan.available;
    if (state.reportedInventory != inventory || state.reportedTier != plan.receivingSlot ||
        state.reportedCap != cap) {
        char message[176]{};
        std::snprintf(message, sizeof(message),
            "BuckMe Capacity: verified checking cap %lld, balance %lld, available %lld (slot %08X).",
            static_cast<long long>(cap), static_cast<long long>(amount),
            static_cast<long long>(plan.available), plan.receivingSlot);
        Log(VISE_LOG_INFO, message);
        state.reportedInventory = inventory;
        state.reportedTier = plan.receivingSlot;
        state.reportedCap = cap;
    }
}

void VISE_CALL Tick(void*, double) noexcept {
    const auto now = GetTickCount64();
    if (state.disabled || state.nextTick > now) {
        return;
    }
    vise_native_ctx_v1 thread{};
    thread.size = sizeof(thread);
    if (state.host->invoke_native(state.host->ctx, currentThreadNative, &thread) != VISE_OK ||
        !thread.return_count || !thread.returns[0] || static_cast<uint32_t>(thread.returns[0]) == UINT32_MAX) {
        return;
    }
    state.nextTick = now + 250;
    if (GetModuleHandleW(L"buckme-limit.asi")) {
        state.disabled = true;
        Log(VISE_LOG_WARN, "BuckMe Capacity: remove buckme-limit.asi and restart the game.");
        return;
    }

    __try {
        UpdateAccount();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        state.disabled = true;
        Log(VISE_LOG_ERROR, "BuckMe Capacity: inventory query faulted. Disabled for this session.");
    }
}

}  // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    constexpr auto required = offsetof(vise_host_api_v1, target_image) + sizeof(vise_host_api_v1::target_image);
    if (!host || host->size < required || host->abi_major != VISE_ABI_MAJOR || host->abi_minor < 2) {
        return VISE_ERR_ABI_MISMATCH;
    }
    if (!info || !host->log || !host->register_tick || !host->unregister_tick ||
        !host->invoke_native || !host->target_image) {
        return VISE_ERR_INVALID_ARG;
    }
    if (state.host) {
        return VISE_ERR_ALREADY_REGISTERED;
    }

    vise_target_image_info_v1 image{};
    image.size = sizeof(image);
    if (host->target_image(host->ctx, &image) != VISE_OK || image.image_size != gameSize ||
        image.coff_timestamp != gameTimestamp || !image.build.data || image.build.len != 7 ||
        std::memcmp(image.build.data, "1.0.2.1", 7) != 0 || !CheckImage(image.base_address)) {
        host->log(host->ctx, VISE_LOG_WARN, View("BuckMe Capacity: unsupported game image."));
        return VISE_ERR_NOT_SUPPORTED;
    }

    state = {};
    state.image = image.base_address;
    state.host = host;
    state.setting = ReadSetting();
    const auto result = host->register_tick(host->ctx, Tick, nullptr, &state.tick);
    if (result != VISE_OK) {
        state = {};
        return result;
    }

    *info = {sizeof(*info), VISE_ABI_MAJOR, 2, View("BuckMe Capacity"), View("1.0.0"), View("p0nx77")};
    Log(VISE_LOG_INFO, "BuckMe Capacity: ready. Waiting for the active checking account.");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (state.host && state.host == host) {
        host->unregister_tick(host->ctx, state.tick);
        state = {};
    }
}
