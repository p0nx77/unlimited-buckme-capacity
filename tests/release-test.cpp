#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>

#include <vise.h>
#include "../src/capacity.hpp"

namespace {
using namespace buckme;
constexpr auto imageSize = 0x0B06D000;
constexpr auto query = 0x123456ull;
constexpr auto store = 0x234567ull;

struct Limit {
    int64_t cap;
    uint32_t slot;
    uint32_t flags;
};

struct Entry {
    uint64_t key[2];
    unsigned char filler[16];
    int64_t amount;
    uint64_t filler2;
    uint32_t slot;
    uint32_t filler3;
};

struct List {
    uint32_t cap;
    uint32_t count;
    Entry* data;
    Entry own[4];
};

static_assert(sizeof(Entry) == 0x38);
static_assert(offsetof(List, own) == 0x10);

unsigned char* image;
std::array<unsigned char, 0x70> catalog{};
std::array<unsigned char, 0x68> row{};
std::array<unsigned char, 0x1A0> inventory{};
std::array<Limit, 24> table{};
std::array<int64_t, slotCount> balance{};
std::array<bool, slotCount> active{};
vise_tick_fn tick;
void* tickUser;
std::string testLog;
bool nativeContext = true;
bool denyExpandedRoom = false;
bool worldReady = true;
unsigned allocatedLists = 0;

void Require(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n%s\n", message, testLog.c_str());
        std::exit(1);
    }
}

template<class T>
void Put(void* address, const T& value) {
    std::memcpy(address, &value, sizeof(value));
}

void Code(size_t rva, std::initializer_list<unsigned char> bytes) {
    Require(VirtualAlloc(image + (rva & ~size_t{4095}), 4096, MEM_COMMIT,
                         PAGE_EXECUTE_READWRITE) != nullptr, "commit game fixture");
    std::memcpy(image + rva, bytes.begin(), bytes.size());
}

template<class T>
void Jump(size_t rva, T target) {
    Code(rva, {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0});
    Put(image + rva + 2, reinterpret_cast<uint64_t>(target));
}

const void* Pathset(uint32_t id) {
    Require(id == checking, "checking lookup");
    return &catalog;
}

bool AddEntry(List* list, uint32_t slot, int64_t amount) {
    if (list->count == list->cap) {
        const auto newCap = list->cap * 2;
        auto* replacement = static_cast<Entry*>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                                                         newCap * sizeof(Entry)));
        Require(replacement != nullptr, "grow slot list fixture");
        std::memcpy(replacement, list->data, list->count * sizeof(Entry));
        Require(list->data == list->own, "only one growth expected");
        list->data = replacement;
        list->cap = newCap;
        ++allocatedLists;
    }
    list->data[list->count++] = {{1, slot}, {}, amount, 0, slot, 0};
    return true;
}

uint8_t Room(uint64_t q, uint32_t item, int64_t budget, List* list, const void* path, void* extra) {
    Require(q == query && item == cash && budget == maximum + 1 && path == &catalog && !extra,
            "room ABI and high 64-bit probe amount");
    for (size_t i = 0; i < slotCount; ++i) {
        if (active[i]) {
            const auto cap = denyExpandedRoom ? definitions[i].vanilla : table[i].cap;
            AddEntry(list, definitions[i].id, std::max<int64_t>(0, cap - balance[i]));
            if (!balance[i]) {
                list->data[list->count - 1].key[0] = 0;
                list->data[list->count - 1].key[1] = 0;
            }
        }
    }
    return list->count != 0;
}

uint8_t Held(uint64_t q, uint32_t item, int64_t demand, List* list, const void* path, void* extra) {
    Require(q == query && item == cash && demand == maximum + 1 && path == &catalog && !extra,
            "held ABI");
    for (size_t i = 0; i < slotCount; ++i) {
        if (balance[i]) {
            AddEntry(list, definitions[i].id, balance[i]);
        }
    }
    return list->count != 0;
}

int64_t Quantity(const void* account, uint32_t item, uint32_t path) {
    Require(account == &inventory && item == cash && path == checking, "quantity ABI");
    int64_t total = 0;
    for (auto value : balance) {
        total += value;
    }
    return total;
}

int32_t ItemMax(uint32_t item, uint32_t slot, uint32_t flags) {
    const auto index = FindSlot(slot);
    Require(item == cash && index < slotCount && flags == 0, "item max ABI");
    return static_cast<int32_t>(table[index].cap);
}

void Free(void* pointer) {
    Require(allocatedLists && HeapFree(GetProcessHeap(), 0, pointer), "free game-owned list");
    --allocatedLists;
}

void SetupImage() {
    image = static_cast<unsigned char*>(VirtualAlloc(nullptr, imageSize, MEM_RESERVE, PAGE_NOACCESS));
    Require(image != nullptr, "reserve game fixture");
    Code(0x0AB56E38, {0});
    Put(image + 0x0AB56E38, &inventory);
    Code(0x02EDE700, {0x48, 0x8B, 0x05, 0x31, 0x87, 0xC7, 0x07, 0x48, 0x85, 0xC0, 0xC3});
    Code(0x03338D40, {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07, 0x5E});
    Jump(0x03338D49, Pathset);
    Code(0x00129270, {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A, 0xB0, 1, 0xC3});
    Code(0x02EC22C0, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0, 0, 0, 0,
                      0x5B, 0x5F, 0x5E, 0x41, 0x5C, 0x41, 0x5E, 0x41, 0x5F});
    Jump(0x02EC22D9, Held);
    Code(0x008F8C70, {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53,
                      0x48, 0x81, 0xEC, 0, 0, 0, 0, 0x5B, 0x5D, 0x5F, 0x5E,
                      0x41, 0x5C, 0x41, 0x5E, 0x41, 0x5F});
    Jump(0x008F8C8B, Room);
    Code(0x00B1EF00, {0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0xA0, 0, 0, 0,
                      0x48, 0x81, 0xC4, 0xA0, 0, 0, 0, 0x5B, 0x5F, 0x5E});
    Jump(0x00B1EF14, Quantity);
    Code(0x01729700, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x89, 0xCF,
                      0x48, 0x83, 0xC4, 0x28, 0x5F, 0x5E});
    Jump(0x0172970E, ItemMax);
    Code(0x017297C7, {0x48, 0x8B, 0x01, 0x48, 0x83, 0xC4, 0x20, 0x5E, 0xC3});
    Code(0x04D9C130, {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC});
    Jump(0x04D9C150, Free);

    Code(0x0ABB75A0, {0});
    Put(image + 0x0ABB75A0, &catalog);
    Put(catalog.data() + 0x58, &row);
    Put(catalog.data() + 0x60, uint16_t{1});
    Put(row.data(), cash);
    Put(row.data() + 0x10, cash);
    Put(row.data() + 0x48, table.data());
    Put(row.data() + 0x50, uint16_t{24});
    Put(inventory.data() + 0x0C, uint32_t{0xC0000003});
    Put(inventory.data() + 0x10, store);
    Put(inventory.data() + 0x198, query);
    FlushInstructionCache(GetCurrentProcess(), image, imageSize);
}

void VISE_CALL Log(void*, vise_log_level_t, vise_str_view_t message) {
    testLog.append(message.data, message.len).push_back('\n');
}

vise_status_t VISE_CALL Target(void*, vise_target_image_info_v1* result) {
    *result = {sizeof(*result), 0x6AF783D4, reinterpret_cast<uint64_t>(image), imageSize, {"1.0.2.1", 7}};
    return VISE_OK;
}

vise_status_t VISE_CALL Register(void*, vise_tick_fn fn, void* user, vise_handle_t* result) {
    tick = fn;
    tickUser = user;
    *result = {};
    return VISE_OK;
}

vise_status_t VISE_CALL Unregister(void*, vise_handle_t) {
    tick = nullptr;
    return VISE_OK;
}

vise_status_t VISE_CALL Invoke(void*, uint64_t native, vise_native_ctx_v1* context) {
    Require(native == 0x9410969FAAADA3CBull, "thread native");
    context->return_count = nativeContext ? 4 : 0;
    context->returns[0] = nativeContext && worldReady ? 27 : 0;
    return VISE_OK;
}

void InitializeSlots(std::initializer_list<size_t> unlocked) {
    active = {};
    balance = {};
    for (auto i : unlocked) {
        active[i] = true;
    }
    for (size_t i = 0; i < slotCount; ++i) {
        table[i] = {definitions[i].vanilla, definitions[i].id, 0};
    }
    table[slotCount] = {20'000, 0xF8248DC6, 0};
}

void Step() {
    Require(tick != nullptr, "callback registered");
    tick(tickUser, 0.016);
    Sleep(260);
    Require(allocatedLists == 0, "all lists released");
    Require(table[slotCount].cap == 20'000, "unrelated cash slot preserved");
}

void CheckCap(int64_t expected) {
    int64_t total = 0;
    for (size_t i = 0; i < slotCount; ++i) {
        if (active[i]) {
            total += table[i].cap;
            Require(table[i].cap >= balance[i], "stored funds stay within slot capacity");
        }
    }
    Require(total == expected, "checking capacity matches requested value");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Require(argc == 3, "provide ASI path and expected cap");
    const auto expected = std::wcstoll(argv[2], nullptr, 10);
    SetupImage();
    HMODULE dll = LoadLibraryW(argv[1]);
    Require(dll != nullptr, "load packaged ASI");
    using Init = vise_status_t (VISE_CALL *)(const vise_host_api_v1*, vise_plugin_info_v1*);
    const auto init = reinterpret_cast<Init>(
        reinterpret_cast<void*>(GetProcAddress(dll, "vise_plugin_init")));
    const auto shutdown = reinterpret_cast<vise_plugin_shutdown_fn>(
        reinterpret_cast<void*>(GetProcAddress(dll, "vise_plugin_shutdown")));
    Require(init && shutdown, "VISE exports");

    vise_host_api_v1 api{};
    api.size = sizeof(api);
    api.abi_major = VISE_ABI_MAJOR;
    api.abi_minor = 8;
    api.log = Log;
    api.target_image = Target;
    api.register_tick = Register;
    api.unregister_tick = Unregister;
    api.invoke_native = Invoke;
    vise_plugin_info_v1 info{};

    const unsigned char first = image[0x017297C7];
    image[0x017297C7] = 0x90;
    Require(init(&api, &info) == VISE_ERR_NOT_SUPPORTED, "changed game code refused");
    image[0x017297C7] = first;
    Require(init(&api, &info) == VISE_OK, "matching game initialization");

    InitializeSlots({1});
    const auto initialBalance = std::min<int64_t>(14'999, expected);
    balance[1] = initialBalance;
    nativeContext = false;
    Step();
    Require(table[1].cap == 15'000, "outside real script callback");
    nativeContext = true;
    worldReady = false;
    Step();
    Require(table[1].cap == 15'000, "no world");
    worldReady = true;
    Step();
    CheckCap(expected);
    Require(balance[1] == initialBalance, "standard account balance preserved");

    // An older save can have money above vanilla in a previously expanded tier.
    balance[1] = expected - 1;
    active[3] = true;
    Step();
    CheckCap(expected);
    Require(balance[1] == expected - 1, "chapter upgrade preserves existing money");

    // Current user's Silver save fixture measured from the running game's checking tree.
    InitializeSlots({1, 3});
    balance[1] = std::min<int64_t>(15'000, expected);
    balance[3] = std::min<int64_t>(83'929, expected - balance[1]);
    Step();
    CheckCap(expected);
    Require(table[1].cap == balance[1] && table[3].cap == expected - balance[1],
            "Silver expands its available slot");

    InitializeSlots({1, 3, 4});
    Step();
    CheckCap(expected);

    InitializeSlots({1, 3, 4, 5});
    Step();
    CheckCap(expected);

    InitializeSlots({1, 2, 3, 4, 5});
    balance[2] = std::min<int64_t>(5'000, expected);
    Step();
    CheckCap(expected);
    Require(table[2].cap == balance[2], "bonus capacity reserved");

    InitializeSlots({0});
    Step();
    CheckCap(expected);

    InitializeSlots({2});
    Step();
    CheckCap(expected);

    InitializeSlots({6});
    Step();
    CheckCap(expected);

    InitializeSlots({});
    Step();
    Require(table[1].cap == 15'000, "locked account untouched");

    if (expected < maximum) {
        InitializeSlots({1, 2});
        balance[1] = expected + 1;
        Step();
        CheckCap(expected + 1);
        Require(table[2].cap == 0, "deposits wait while existing cash exceeds the setting");
        balance[1] = expected - 1;
        Step();
        CheckCap(expected);
    }

    InitializeSlots({1, 3});
    denyExpandedRoom = true;
    Step();
    Require(table[1].cap == 15'000 && table[3].cap == 85'000,
            "no claimed success and no retained patch when engine room disagrees");
    Require(testLog.find("did not match") != std::string::npos, "failed verification logged");
    denyExpandedRoom = false;

    shutdown(&api);
    Require(tick == nullptr, "tick unregistered");
    FreeLibrary(dll);
    VirtualFree(image, 0, MEM_RELEASE);
    std::printf("Packaged ASI passed all active-tier and world-load fixtures at %lld.\n",
                static_cast<long long>(expected));
}
