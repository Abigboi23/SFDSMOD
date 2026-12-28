#include "dsr_sdk/config.hpp"
#include "dsr_sdk/engine/addresses.hpp"
#include "dsr_sdk/engine/rtti.hpp"
#include "dsr_sdk/memory.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define TEST_CHECK(cond)                                                              \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "TEST_CHECK failed (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
            std::abort();                                                             \
        }                                                                             \
    } while (false)

namespace {

void TestIniParser() {
    const char* sample = R"(
# Comment
[sdk]
enable_console = true
enable_diagnostics = false
log_level = debug
log_file = custom.log

[session]
max_players = 12
)";

    const dsr::SdkConfig cfg = dsr::SdkConfig::ParseIniText(sample);
    TEST_CHECK(cfg.enableConsole == true);
    TEST_CHECK(cfg.enableDiagnostics == false);
    TEST_CHECK(cfg.logLevel == dsr::log::Level::Debug);
    TEST_CHECK(cfg.logFileName == "custom.log");
    TEST_CHECK(cfg.GetInt("session", "max_players", 6) == 12);
    TEST_CHECK(cfg.GetInt("session", "missing_key", 42) == 42);
}

void TestPatternScanner() {
    const std::vector<std::uint8_t> buf = {
        0x55, 0x48, 0x89, 0xE5, 0x48, 0x8B, 0x05, 0x11, 0x22, 0x33, 0x44, 0x48, 0x85, 0xC0, 0x74, 0x05
    };

    const auto match = dsr::mem::PatternScanBuffer(buf, "48 8B 05 ?? ?? ?? ?? 48 85 C0");
    TEST_CHECK(match.has_value());
    TEST_CHECK(*match == 4);

    const auto noMatch = dsr::mem::PatternScanBuffer(buf, "48 8B 05 ?? ?? ?? ?? FF FF");
    TEST_CHECK(!noMatch.has_value());

    const auto invalid = dsr::mem::PatternScanBuffer(buf, "ZZ 8B");
    TEST_CHECK(!invalid.has_value());
}

void TestPointerChain() {
    struct Node {
        std::uintptr_t nextPtr;
        std::uint32_t value;
    };

    Node leaf{};
    leaf.value = 0x1337BEEF;

    struct Root {
        std::uint64_t pad;
        Node* child;
    } root{};
    root.child = &leaf;

    Root* rootPtr = &root;
    const auto resolved = dsr::mem::ResolvePointerChain(
        reinterpret_cast<std::uintptr_t>(&rootPtr),
        { static_cast<std::ptrdiff_t>(offsetof(Root, child)),
          static_cast<std::ptrdiff_t>(offsetof(Node, value)) });

    TEST_CHECK(resolved.has_value());
    auto val = dsr::mem::TryRead<std::uint32_t>(*resolved);
    TEST_CHECK(val.has_value());
    TEST_CHECK(*val == 0x1337BEEF);

    Root* nullRoot = nullptr;
    const auto bad = dsr::mem::ResolvePointerChain(
        reinterpret_cast<std::uintptr_t>(&nullRoot), { 0x8 });
    TEST_CHECK(!bad.has_value());
}

void TestSyntheticMsvcRtti() {
    struct CompleteObjectLocatorX64 {
        std::uint32_t signature;
        std::uint32_t offset;
        std::uint32_t cdOffset;
        std::uint32_t pTypeDescriptor;
        std::uint32_t pClassDescriptor;
        std::uint32_t pSelf;
    };

    struct TypeDescriptorX64 {
        std::uintptr_t pVFTable;
        std::uintptr_t spare;
        char name[64];
    };

    // Build a synthetic contiguous buffer mimicking image_base = buffer.data()
    alignas(16) std::array<std::uint8_t, 512> image{};
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(image.data());

    const std::uint32_t tdRva = 0x20;
    const std::uint32_t colRva = 0x90;
    const std::uint32_t vftSlotRva = 0xC0; // vftable[-1] lives at 0xC0, vftable[0] at 0xC8

    auto* td = reinterpret_cast<TypeDescriptorX64*>(image.data() + tdRva);
    std::snprintf(td->name, sizeof(td->name), ".?AVWorldChrManImp@NS_FRPG@@");

    auto* col = reinterpret_cast<CompleteObjectLocatorX64*>(image.data() + colRva);
    col->signature = 1;
    col->pTypeDescriptor = tdRva;
    col->pSelf = colRva;

    auto* vftSlot = reinterpret_cast<std::uintptr_t*>(image.data() + vftSlotRva);
    *vftSlot = base + colRva;

    struct FakeObject {
        std::uintptr_t vptr;
    } obj{};
    obj.vptr = base + vftSlotRva + sizeof(std::uintptr_t);

    auto name = dsr::rtti::GetRawTypeName(&obj);
    TEST_CHECK(name.has_value());
    TEST_CHECK(*name == ".?AVWorldChrManImp@NS_FRPG@@");
    TEST_CHECK(dsr::rtti::TypeNameContains(&obj, "WorldChrManImp"));
}

void TestVerifiedAddressConstants() {
    TEST_CHECK(dsr::mem::kExpectedImageBase == 0x140000000ULL);
    TEST_CHECK(dsr::addr::globals::WorldChrManImpPtr == 0x141c77e50ULL);
    TEST_CHECK(dsr::addr::globals::FrpgSessionManagerImpPtr == 0x141c7d010ULL);
    TEST_CHECK(dsr::addr::globals::FrpgNetManImpPtr == 0x141c8a9a0ULL);
    TEST_CHECK(dsr::addr::globals::MsbManPtr == 0x141c7db38ULL);
    TEST_CHECK(dsr::addr::globals::GameDataManPtr == 0x141c8a530ULL);
    TEST_CHECK(dsr::addr::globals::GameHeapPtr == 0x141b68f10ULL);
    TEST_CHECK(dsr::addr::funcs::GameDataMan_GetGuestSlot == 0x1407555d0ULL);
    TEST_CHECK(dsr::addr::funcs::GameDataMan_FindFreeGuestSlot == 0x1407557c0ULL);
    TEST_CHECK(dsr::addr::funcs::PlayerGameData_Ctor == 0x1407613a0ULL);
    TEST_CHECK(dsr::addr::funcs::WorldChrMan_AllocRemotePool == 0x14033ee60ULL);
}

} // namespace

int main() {
    TestIniParser();
    TestPatternScanner();
    TestPointerChain();
    TestSyntheticMsvcRtti();
    TestVerifiedAddressConstants();
    std::puts("All dsr_sdk_tests passed!");
    return 0;
}
