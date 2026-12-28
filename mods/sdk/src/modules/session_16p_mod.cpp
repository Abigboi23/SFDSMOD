#include "dsr_sdk/engine/addresses.hpp"
#include "dsr_sdk/log.hpp"
#include "dsr_sdk/memory.hpp"
#include "dsr_sdk/mod.hpp"
#include "dsr_sdk/net/p2p_session.hpp"
#include "dsr_sdk/sdk.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

constexpr std::size_t kVanillaGuestCount = 5;
constexpr std::size_t kNpcSlotCount = 0x28;          // 40 NPC slots in GameDataMan + 0x30
constexpr std::size_t kPlayerGameDataSize = 0x660;   // Observed in GameDataMan_Ctor (0x140754b10)
constexpr std::size_t kMaxSupportedPlayers = 16;     // 1 host + 15 remote guests
constexpr std::size_t kMaxSupportedGuests = kMaxSupportedPlayers - 1;

// GameDataMan offsets observed in 0x140754b10 / 0x140754ff0 / 0x140755600
constexpr std::size_t kGdmHostDataOff = 0x10;
constexpr std::size_t kGdmGuestArrayOff = 0x18;
constexpr std::size_t kGdmStatusArrayOff = 0x28;
constexpr std::size_t kGdmNpcArrayOff = 0x30;
constexpr std::size_t kGdmExtraParamOff = 0xe0;

// PlayerGameData offsets observed in 0x140755820 / 0x140755600
constexpr std::size_t kPgdPlayerIdOff = 0x10;
constexpr std::size_t kPgdStateWordOff = 0x611;

// FrpgSessionManagerImp offsets observed in 0x1405094e0
constexpr std::size_t kSessMaxPlayersOff = 0xf4;
constexpr std::size_t kSessAltCapOff = 0x2e8;

// WorldChrManImp pool struct (+0x38 / +0x50) observed in 0x14033ee60 / 0x14033efa0
constexpr std::size_t kWcmPoolEntrySize = 0x38;
struct WorldChrManSlotPool {
    std::int32_t capacity;
    std::uint32_t pad04;
    std::uint8_t* entries;
    std::int32_t used;
    std::uint32_t pad14;
};
static_assert(sizeof(WorldChrManSlotPool) == 0x18);

using FnGameDataManCtor = void* (*)(void* self);
using FnGameDataManDtor = void (*)(void* self);
using FnSessionMgrCtor = void* (*)(void* self, void* a2, void* a3, void* a4);
using FnAllocRemotePool = void (*)(WorldChrManSlotPool* pool);
using FnFreeSlotPool = void (*)(WorldChrManSlotPool* pool);
using FnSlotEntryCtor = void (*)(void* entry, std::int32_t zero);
using FnPlayerGameDataCtor = void* (*)(void* self, std::uint8_t isHost, std::int32_t a3);
using FnGetGuestSlot = void* (*)(std::uint32_t slot);
using FnFindByPlayerId = void* (*)(std::int32_t playerId);
using FnFindByPlayerIdWithFlag = void* (*)(std::int32_t playerId, std::uint8_t* outIsGuest);
using FnGetByOnlineId = void* (*)(const void* onlineId);
using FnFindFreeGuestSlot = std::int32_t (*)();
using FnSlotVoid = void (*)(std::int32_t slot);
using FnSetGuestBit = void (*)(std::int32_t slot, std::uint8_t enabled);
using FnIsGuestReady = std::uint8_t (*)(std::int32_t slot);
using FnExtraFlagThis = std::uint8_t (*)(void* self, std::int32_t playerId);
using FnExtraFlagGlobal = std::uint8_t (*)(std::int32_t playerId);
using FnOnlineIdIsLocal = std::uint8_t (*)(const void* onlineId);
using FnOnlineIdCopy = void* (*)(void* dst64, const void* src);
using FnSessionFindGuestSlot = std::int32_t (*)(void* sessionMgr, void* copiedOnlineId);
using FnSessionOnlineReady = std::uint8_t (*)();

// SteamNetworking005 vtable methods (ISteamNetworking) observed in 0x1410ba17c / 0x1410b87c2 / 0x1410b6d5b / 0x1410bdf69
using FnSteamSendP2P = std::uint8_t (*)(
    void* self,
    std::uint64_t steamIdRemote,
    const void* pubData,
    std::uint32_t cubData,
    int sendType,
    int channel);
using FnSteamIsP2PAvail = std::uint8_t (*)(void* self, std::uint32_t* outMsgSize, int channel);
using FnSteamReadP2P = std::uint8_t (*)(
    void* self,
    void* pubDest,
    std::uint32_t cubDest,
    std::uint32_t* outMsgSize,
    std::uint64_t* outSteamIdRemote,
    int channel);
using FnSteamPeerBool = std::uint8_t (*)(void* self, std::uint64_t steamIdRemote);

FnSessionOnlineReady g_origOnlineReady = nullptr;
FnSteamSendP2P g_origSteamSendP2P = nullptr;
FnSteamIsP2PAvail g_origSteamIsP2PAvail = nullptr;
FnSteamReadP2P g_origSteamReadP2P = nullptr;
FnSteamPeerBool g_origSteamAcceptP2P = nullptr;
FnSteamPeerBool g_origSteamCloseP2P = nullptr;

FnGameDataManCtor g_origGdmCtor = nullptr;
FnGameDataManDtor g_origGdmDtor = nullptr;
FnSessionMgrCtor g_origSessionCtor = nullptr;
FnAllocRemotePool g_origAllocRemotePool = nullptr;

// Originals kept for hook chaining/debug, even though our detours fully replace them.
FnGetGuestSlot g_origGetGuestSlot = nullptr;
FnFindByPlayerId g_origFindByPlayerId = nullptr;
FnFindByPlayerIdWithFlag g_origFindByIdWithFlag = nullptr;
FnGetByOnlineId g_origGetByOnlineId = nullptr;
FnFindFreeGuestSlot g_origFindFreeSlot = nullptr;
FnSlotVoid g_origClaimSlot = nullptr;
FnSlotVoid g_origFreeSlot = nullptr;
FnSetGuestBit g_origSetBit1 = nullptr;
FnSetGuestBit g_origSetBit2 = nullptr;
FnSetGuestBit g_origSetBit3 = nullptr;
FnSetGuestBit g_origSetBit4 = nullptr;
FnIsGuestReady g_origIsReady = nullptr;
FnExtraFlagThis g_origSetExtraThis = nullptr;
FnExtraFlagThis g_origGetExtraThis = nullptr;
FnExtraFlagGlobal g_origSetExtraGlobal = nullptr;
FnExtraFlagGlobal g_origGetExtraGlobal = nullptr;

struct Session16pState {
    std::uint32_t targetTotalPlayers = 16;
    std::uint32_t targetGuestSlots = 15;

    void* origGuestArray = nullptr;
    void* origStatusArray = nullptr;

    std::uint8_t* rawGuestBuffer = nullptr; // 16B header + targetGuestSlots * 0x660
    std::uint8_t* guestArray = nullptr;     // rawGuestBuffer + 0x10
    std::array<std::uint8_t, kMaxSupportedGuests> guestStatus{};
    std::array<std::uint8_t, kMaxSupportedGuests> guestExtraFlags{};
} g_state;

inline std::uint8_t* GetGameDataMan() {
    auto ptr = dsr::mem::TryRead<std::uintptr_t>(
        dsr::mem::Rebase(dsr::addr::globals::GameDataManPtr));
    return (ptr && *ptr != 0) ? reinterpret_cast<std::uint8_t*>(*ptr) : nullptr;
}

inline std::uint8_t* GuestEntryAt(std::uint8_t* guestBase, std::size_t idx) {
    return guestBase + idx * kPlayerGameDataSize;
}

std::int32_t FindGuestIndexByPlayerId(std::int32_t playerId) {
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr) {
        return -1;
    }
    auto* guestBase = *reinterpret_cast<std::uint8_t**>(gdm + kGdmGuestArrayOff);
    if (guestBase == nullptr) {
        return -1;
    }
    const std::size_t count = (g_state.guestArray == guestBase) ? g_state.targetGuestSlots : kVanillaGuestCount;
    for (std::size_t i = 0; i < count; ++i) {
        auto* entry = GuestEntryAt(guestBase, i);
        if (*reinterpret_cast<const std::int32_t*>(entry + kPgdPlayerIdOff) == playerId) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

void DestroyExpandedGuestArray(std::uint8_t* gdm) {
    if (g_state.guestArray == nullptr) {
        return;
    }
    for (std::size_t i = 0; i < g_state.targetGuestSlots; ++i) {
        auto* entry = GuestEntryAt(g_state.guestArray, i);
        auto** vtable = *reinterpret_cast<void***>(entry);
        if (vtable != nullptr) {
            // Mirror GameDataMan_Dtor (0x140754ff0): vfunc[4] (+0x20) then vfunc[0] (+0x00, 0)
            using FnVfunc20 = void (*)(void*);
            using FnVfunc00 = void (*)(void*, std::uint8_t);
            if (vtable[4] != nullptr) {
                reinterpret_cast<FnVfunc20>(vtable[4])(entry);
            }
            if (vtable[0] != nullptr) {
                reinterpret_cast<FnVfunc00>(vtable[0])(entry, 0);
            }
        }
    }
    if (gdm != nullptr) {
        *reinterpret_cast<void**>(gdm + kGdmGuestArrayOff) = g_state.origGuestArray;
        *reinterpret_cast<void**>(gdm + kGdmStatusArrayOff) = g_state.origStatusArray;
    }
    _aligned_free(g_state.rawGuestBuffer);
    g_state.rawGuestBuffer = nullptr;
    g_state.guestArray = nullptr;
    g_state.origGuestArray = nullptr;
    g_state.origStatusArray = nullptr;
}

bool ExpandGameDataMan(std::uint8_t* gdm) {
    if (gdm == nullptr || g_state.guestArray != nullptr) {
        return false;
    }

    g_state.origGuestArray = *reinterpret_cast<void**>(gdm + kGdmGuestArrayOff);
    g_state.origStatusArray = *reinterpret_cast<void**>(gdm + kGdmStatusArrayOff);
    g_state.guestStatus.fill(0);
    g_state.guestExtraFlags.fill(0);

    const std::size_t totalBytes = 0x10 + g_state.targetGuestSlots * kPlayerGameDataSize;
    auto* raw = static_cast<std::uint8_t*>(_aligned_malloc(totalBytes, 16));
    if (raw == nullptr) {
        DSR_LOG_ERROR("session16p", "Failed allocating %zu-byte expanded guest PlayerGameData array", totalBytes);
        return false;
    }
    std::memset(raw, 0, totalBytes);

    auto* base = raw + 0x10;
    *reinterpret_cast<std::uintptr_t*>(base - 0x10) = reinterpret_cast<std::uintptr_t>(raw);
    *reinterpret_cast<std::uint64_t*>(base - 0x8) = g_state.targetGuestSlots;

    const auto pgdCtor = reinterpret_cast<FnPlayerGameDataCtor>(
        dsr::mem::Rebase(dsr::addr::funcs::PlayerGameData_Ctor));
    void* extraParam = *reinterpret_cast<void**>(gdm + kGdmExtraParamOff);

    for (std::size_t i = 0; i < g_state.targetGuestSlots; ++i) {
        auto* entry = GuestEntryAt(base, i);
        pgdCtor(entry, 0, -1);
        auto** vtable = *reinterpret_cast<void***>(entry);
        if (vtable != nullptr && vtable[3] != nullptr) {
            using FnVfunc18 = void (*)(void*, void*);
            reinterpret_cast<FnVfunc18>(vtable[3])(entry, extraParam);
        }
    }

    g_state.rawGuestBuffer = raw;
    g_state.guestArray = base;

    *reinterpret_cast<void**>(gdm + kGdmGuestArrayOff) = g_state.guestArray;
    *reinterpret_cast<void**>(gdm + kGdmStatusArrayOff) = g_state.guestStatus.data();

    DSR_LOG_INFO("session16p", "Expanded GameDataMan guest array to %u slots (%u total players)",
        g_state.targetGuestSlots, g_state.targetTotalPlayers);
    return true;
}

void* Hook_GameDataMan_Ctor(void* self) {
    DSR_LOG_INFO("session16p", "Hook_GameDataMan_Ctor entered (self=%p)", self);
    void* res = g_origGdmCtor(self);
    auto* gdm = static_cast<std::uint8_t*>(self);
    if (gdm == nullptr) {
        return res;
    }
    DSR_LOG_INFO("session16p", "Original GameDataMan_Ctor returned (res=%p, origGuest=%p, origStatus=%p, extraParam=%p)",
        res,
        *reinterpret_cast<void**>(gdm + kGdmGuestArrayOff),
        *reinterpret_cast<void**>(gdm + kGdmStatusArrayOff),
        *reinterpret_cast<void**>(gdm + kGdmExtraParamOff));

    ExpandGameDataMan(gdm);
    return res;
}

void Hook_GameDataMan_Dtor(void* self) {
    DestroyExpandedGuestArray(static_cast<std::uint8_t*>(self));
    g_origGdmDtor(self);
}

void PatchSessionManagerCaps(std::uint8_t* base) {
    if (base == nullptr) {
        return;
    }
    *reinterpret_cast<std::uint32_t*>(base + kSessMaxPlayersOff) = g_state.targetTotalPlayers;
    *reinterpret_cast<std::uint32_t*>(base + kSessAltCapOff) = g_state.targetTotalPlayers;
    DSR_LOG_INFO("session16p", "Patched FrpgSessionManagerImp caps (+0xf4/+0x2e8) to %u",
        g_state.targetTotalPlayers);
}

void* Hook_SessionManager_Ctor(void* self, void* a2, void* a3, void* a4) {
    void* res = g_origSessionCtor(self, a2, a3, a4);
    PatchSessionManagerCaps(static_cast<std::uint8_t*>(self));
    return res;
}

bool ExpandWorldChrManRemotePool(WorldChrManSlotPool* pool, bool allowFallback) {
    if (pool == nullptr) {
        return false;
    }
    if (pool->entries != nullptr &&
        pool->capacity >= static_cast<std::int32_t>(g_state.targetTotalPlayers)) {
        return true;
    }

    const auto freePool = reinterpret_cast<FnFreeSlotPool>(
        dsr::mem::Rebase(dsr::addr::funcs::WorldChrMan_FreeSlotPool));
    freePool(pool);

    auto heapPtr = dsr::mem::TryRead<std::uintptr_t>(
        dsr::mem::Rebase(dsr::addr::globals::GameHeapPtr));
    if (!heapPtr || *heapPtr == 0) {
        DSR_LOG_ERROR("session16p", "GameHeapPtr null in AllocRemotePool");
        if (allowFallback && g_origAllocRemotePool != nullptr) {
            g_origAllocRemotePool(pool);
        }
        return false;
    }

    void* heap = reinterpret_cast<void*>(*heapPtr);
    auto** heapVtable = *reinterpret_cast<void***>(heap);
    using FnHeapAlloc = void* (*)(void* heap, std::size_t size, std::size_t align);
    auto* heapAlloc = reinterpret_cast<FnHeapAlloc>(heapVtable[10]); // +0x50

    const std::size_t count = g_state.targetTotalPlayers;
    const std::size_t bytes = count * kWcmPoolEntrySize;
    auto* entries = static_cast<std::uint8_t*>(heapAlloc(heap, bytes, 8));
    if (entries == nullptr) {
        DSR_LOG_ERROR("session16p", "Failed allocating %zu-byte WorldChrMan remote pool", bytes);
        if (allowFallback && g_origAllocRemotePool != nullptr) {
            g_origAllocRemotePool(pool);
        }
        return false;
    }

    std::memset(entries, 0, bytes);
    pool->capacity = static_cast<std::int32_t>(count);
    pool->entries = entries;

    const auto entryCtor = reinterpret_cast<FnSlotEntryCtor>(
        dsr::mem::Rebase(dsr::addr::funcs::WorldChrMan_SlotEntry_Ctor));
    for (std::size_t i = 0; i < count; ++i) {
        entryCtor(entries + i * kWcmPoolEntrySize, 0);
    }

    DSR_LOG_INFO("session16p", "Expanded WorldChrManImp+0x38 remote pool to %zu slots (%zu bytes)",
        count, bytes);
    return true;
}

void Hook_WorldChrMan_AllocRemotePool(WorldChrManSlotPool* pool) {
    ExpandWorldChrManRemotePool(pool, true);
}

void* Hook_GetGuestSlot(std::uint32_t slot) {
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr || slot >= g_state.targetGuestSlots) {
        return nullptr;
    }
    auto* guestBase = *reinterpret_cast<std::uint8_t**>(gdm + kGdmGuestArrayOff);
    return guestBase ? GuestEntryAt(guestBase, slot) : nullptr;
}

void* Hook_FindByPlayerIdWithFlag(std::int32_t playerId, std::uint8_t* outIsGuest) {
    if (outIsGuest != nullptr) {
        *outIsGuest = 0;
    }
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr) {
        return nullptr;
    }
    auto* host = *reinterpret_cast<std::uint8_t**>(gdm + kGdmHostDataOff);
    if (host != nullptr && *reinterpret_cast<const std::int32_t*>(host + kPgdPlayerIdOff) == playerId) {
        return host;
    }
    const std::int32_t guestIdx = FindGuestIndexByPlayerId(playerId);
    if (guestIdx >= 0) {
        if (outIsGuest != nullptr) {
            *outIsGuest = 1;
        }
        auto* guestBase = *reinterpret_cast<std::uint8_t**>(gdm + kGdmGuestArrayOff);
        return GuestEntryAt(guestBase, static_cast<std::size_t>(guestIdx));
    }
    auto** npcArray = *reinterpret_cast<std::uint8_t***>(gdm + kGdmNpcArrayOff);
    if (npcArray != nullptr) {
        for (std::size_t i = 0; i < kNpcSlotCount; ++i) {
            auto* npc = npcArray[i];
            if (npc != nullptr && *reinterpret_cast<const std::int32_t*>(npc + kPgdPlayerIdOff) == playerId) {
                return npc;
            }
        }
    }
    return nullptr;
}

void* Hook_FindByPlayerId(std::int32_t playerId) {
    return Hook_FindByPlayerIdWithFlag(playerId, nullptr);
}

void* Hook_GetByOnlineId(const void* onlineId) {
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr) {
        return nullptr;
    }
    const auto isLocal = reinterpret_cast<FnOnlineIdIsLocal>(
        dsr::mem::Rebase(dsr::addr::funcs::OnlineId_IsLocal));
    if (isLocal(onlineId) != 0) {
        return *reinterpret_cast<void**>(gdm + kGdmHostDataOff);
    }

    auto sessPtr = dsr::mem::TryRead<std::uintptr_t>(
        dsr::mem::Rebase(dsr::addr::globals::FrpgSessionManagerImpPtr));
    if (!sessPtr || *sessPtr == 0) {
        return nullptr;
    }

    alignas(16) std::array<std::uint8_t, 64> tmpId{};
    const auto copyId = reinterpret_cast<FnOnlineIdCopy>(
        dsr::mem::Rebase(dsr::addr::funcs::OnlineId_Copy));
    const auto findSlot = reinterpret_cast<FnSessionFindGuestSlot>(
        dsr::mem::Rebase(dsr::addr::funcs::SessionManager_FindGuestSlot));

    void* copied = copyId(tmpId.data(), onlineId);
    const std::int32_t slot = findSlot(reinterpret_cast<void*>(*sessPtr), copied);
    if (slot < 0 || static_cast<std::uint32_t>(slot) >= g_state.targetGuestSlots) {
        return nullptr;
    }
    auto* guestBase = *reinterpret_cast<std::uint8_t**>(gdm + kGdmGuestArrayOff);
    return guestBase ? GuestEntryAt(guestBase, static_cast<std::size_t>(slot)) : nullptr;
}

std::int32_t Hook_FindFreeGuestSlot() {
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr) {
        return -1;
    }
    const auto* status = *reinterpret_cast<const std::uint8_t* const*>(gdm + kGdmStatusArrayOff);
    if (status == nullptr) {
        return -1;
    }
    for (std::size_t i = 0; i < g_state.targetGuestSlots; ++i) {
        if (status[i] == 0) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

void Hook_ClaimGuestSlot(std::int32_t slot) {
    if (slot < 0 || static_cast<std::size_t>(slot) >= g_state.targetGuestSlots) {
        return;
    }
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr) {
        return;
    }
    if (auto* status = *reinterpret_cast<std::uint8_t**>(gdm + kGdmStatusArrayOff)) {
        status[slot] |= 0x01;
    }
    g_state.guestExtraFlags[static_cast<std::size_t>(slot)] = 0;
}

void Hook_FreeGuestSlot(std::int32_t slot) {
    if (slot < 0 || static_cast<std::size_t>(slot) >= g_state.targetGuestSlots) {
        return;
    }
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr) {
        return;
    }
    if (auto* guestBase = *reinterpret_cast<std::uint8_t**>(gdm + kGdmGuestArrayOff)) {
        auto* entry = GuestEntryAt(guestBase, static_cast<std::size_t>(slot));
        *reinterpret_cast<std::int32_t*>(entry + kPgdPlayerIdOff) = -1;
        *reinterpret_cast<std::uint16_t*>(entry + kPgdStateWordOff) = 0;
    }
    if (auto* status = *reinterpret_cast<std::uint8_t**>(gdm + kGdmStatusArrayOff)) {
        status[slot] = 0;
    }
    g_state.guestExtraFlags[static_cast<std::size_t>(slot)] = 0;
}

void SetGuestStatusBit(std::int32_t slot, std::uint8_t mask, std::uint8_t enabled) {
    if (slot < 0 || static_cast<std::size_t>(slot) >= g_state.targetGuestSlots) {
        return;
    }
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr) {
        return;
    }
    if (auto* status = *reinterpret_cast<std::uint8_t**>(gdm + kGdmStatusArrayOff)) {
        if (enabled != 0) {
            status[slot] |= mask;
        } else {
            status[slot] &= static_cast<std::uint8_t>(~mask);
        }
    }
}

void Hook_SetGuestBit1(std::int32_t slot, std::uint8_t enabled) { SetGuestStatusBit(slot, 0x02, enabled); }
void Hook_SetGuestBit2(std::int32_t slot, std::uint8_t enabled) { SetGuestStatusBit(slot, 0x04, enabled); }
void Hook_SetGuestBit3(std::int32_t slot, std::uint8_t enabled) { SetGuestStatusBit(slot, 0x08, enabled); }
void Hook_SetGuestBit4(std::int32_t slot, std::uint8_t enabled) { SetGuestStatusBit(slot, 0x10, enabled); }

std::uint8_t Hook_IsGuestSlotReady(std::int32_t slot) {
    if (slot < 0 || static_cast<std::size_t>(slot) >= g_state.targetGuestSlots) {
        return 0;
    }
    auto* gdm = GetGameDataMan();
    if (gdm == nullptr) {
        return 0;
    }
    const auto* status = *reinterpret_cast<const std::uint8_t* const*>(gdm + kGdmStatusArrayOff);
    return (status != nullptr && status[slot] == 0x1F) ? 1 : 0;
}

std::uint8_t Hook_SetExtraFlagGlobal(std::int32_t playerId) {
    const std::int32_t idx = FindGuestIndexByPlayerId(playerId);
    if (idx < 0) {
        return 0;
    }
    g_state.guestExtraFlags[static_cast<std::size_t>(idx)] = 1;
    return 1;
}

std::uint8_t Hook_GetExtraFlagGlobal(std::int32_t playerId) {
    const std::int32_t idx = FindGuestIndexByPlayerId(playerId);
    if (idx < 0) {
        return 0;
    }
    return g_state.guestExtraFlags[static_cast<std::size_t>(idx)];
}

std::uint8_t Hook_SetExtraFlagThis(void* /*self*/, std::int32_t playerId) {
    return Hook_SetExtraFlagGlobal(playerId);
}

std::uint8_t Hook_GetExtraFlagThis(void* /*self*/, std::int32_t playerId) {
    return Hook_GetExtraFlagGlobal(playerId);
}

/// Installs all hooks needed to expand GameDataMan & FrpgSessionManagerImp to 16 players.
/// Note: Full 16-player sessions also require expanding WorldChrManImp's .text[8] slot
/// allocator (0x1403718f0) and replacing FromNet matchmaking RPCs with custom P2P.
std::uint8_t Hook_SessionOnlineReady() {
    if (dsr::net::P2pSessionService::Instance().IsCustomP2pActive()) {
        return 1;
    }
    return g_origOnlineReady != nullptr ? g_origOnlineReady() : 0;
}

std::uint8_t Hook_SteamSendP2P(
    void* self,
    std::uint64_t steamIdRemote,
    const void* pubData,
    std::uint32_t cubData,
    int sendType,
    int channel) {
    auto& p2p = dsr::net::P2pSessionService::Instance();
    if (p2p.IsCustomP2pActive()) {
        return p2p.SendP2pPacket(steamIdRemote, channel, pubData, cubData) ? 1 : 0;
    }
    return g_origSteamSendP2P != nullptr
        ? g_origSteamSendP2P(self, steamIdRemote, pubData, cubData, sendType, channel)
        : 0;
}

std::uint8_t Hook_SteamIsP2PAvailable(void* self, std::uint32_t* outMsgSize, int channel) {
    auto& p2p = dsr::net::P2pSessionService::Instance();
    if (p2p.IsCustomP2pActive()) {
        return p2p.IsP2pPacketAvailable(outMsgSize, channel) ? 1 : 0;
    }
    return g_origSteamIsP2PAvail != nullptr
        ? g_origSteamIsP2PAvail(self, outMsgSize, channel)
        : 0;
}

std::uint8_t Hook_SteamReadP2P(
    void* self,
    void* pubDest,
    std::uint32_t cubDest,
    std::uint32_t* outMsgSize,
    std::uint64_t* outSteamIdRemote,
    int channel) {
    auto& p2p = dsr::net::P2pSessionService::Instance();
    if (p2p.IsCustomP2pActive()) {
        return p2p.ReadP2pPacket(pubDest, cubDest, outMsgSize, outSteamIdRemote, channel) ? 1 : 0;
    }
    return g_origSteamReadP2P != nullptr
        ? g_origSteamReadP2P(self, pubDest, cubDest, outMsgSize, outSteamIdRemote, channel)
        : 0;
}

std::uint8_t Hook_SteamAcceptP2P(void* self, std::uint64_t steamIdRemote) {
    if (dsr::net::P2pSessionService::Instance().IsCustomP2pActive()) {
        return 1;
    }
    return g_origSteamAcceptP2P != nullptr ? g_origSteamAcceptP2P(self, steamIdRemote) : 0;
}

std::uint8_t Hook_SteamCloseP2P(void* self, std::uint64_t steamIdRemote) {
    if (dsr::net::P2pSessionService::Instance().IsCustomP2pActive()) {
        return 1;
    }
    return g_origSteamCloseP2P != nullptr ? g_origSteamCloseP2P(self, steamIdRemote) : 0;
}

void InstallSteamNetworkingBridge(dsr::SdkContext& ctx) {
    const std::uintptr_t netPtrSlot = dsr::mem::Rebase(dsr::addr::globals::SteamInterfacesPtr) + 0x40;
    const auto steamNetObj = dsr::mem::TryRead<std::uintptr_t>(netPtrSlot);
    if (!steamNetObj || *steamNetObj == 0) {
        DSR_LOG_WARN("session16p", "SteamNetworking005 interface not ready yet; skipping P2P vtable bridge");
        return;
    }
    const auto vtableAddr = dsr::mem::TryRead<std::uintptr_t>(*steamNetObj);
    if (!vtableAddr || *vtableAddr == 0) {
        DSR_LOG_WARN("session16p", "SteamNetworking005 vtable unreadable; skipping P2P vtable bridge");
        return;
    }

    ctx.hooks.HookVTableSlot("SteamNet_SendP2PPacket", *vtableAddr, 0,
        reinterpret_cast<void*>(&Hook_SteamSendP2P), reinterpret_cast<void**>(&g_origSteamSendP2P));
    ctx.hooks.HookVTableSlot("SteamNet_IsP2PPacketAvailable", *vtableAddr, 1,
        reinterpret_cast<void*>(&Hook_SteamIsP2PAvailable), reinterpret_cast<void**>(&g_origSteamIsP2PAvail));
    ctx.hooks.HookVTableSlot("SteamNet_ReadP2PPacket", *vtableAddr, 2,
        reinterpret_cast<void*>(&Hook_SteamReadP2P), reinterpret_cast<void**>(&g_origSteamReadP2P));
    ctx.hooks.HookVTableSlot("SteamNet_AcceptP2PSessionWithUser", *vtableAddr, 3,
        reinterpret_cast<void*>(&Hook_SteamAcceptP2P), reinterpret_cast<void**>(&g_origSteamAcceptP2P));
    ctx.hooks.HookVTableSlot("SteamNet_CloseP2PSessionWithUser", *vtableAddr, 4,
        reinterpret_cast<void*>(&Hook_SteamCloseP2P), reinterpret_cast<void**>(&g_origSteamCloseP2P));
}

class Session16pMod final : public dsr::IMod {
public:
    std::string_view Name() const override { return "sdk.session_16p"; }
    std::string_view Version() const override { return "0.1.0-wip"; }

    bool OnLoad(dsr::SdkContext& ctx) override {
        if (!ctx.config.GetBool("session_16p", "enabled", false)) {
            DSR_LOG_INFO("session16p", "Disabled by dsr_sdk.ini ([session_16p] enabled = false)");
            return false;
        }

        const int requested = ctx.config.GetInt("session_16p", "max_players", 16);
        const int clamped = std::clamp(requested, 6, static_cast<int>(kMaxSupportedPlayers));
        g_state.targetTotalPlayers = static_cast<std::uint32_t>(clamped);
        g_state.targetGuestSlots = g_state.targetTotalPlayers - 1;

        DSR_LOG_WARN("session16p",
            "Experimental GameDataMan/SessionManager 16-player hooks enabled (max_players=%u). "
            "Deferring .text patches until DirectInput8Create to avoid early startup checks.",
            g_state.targetTotalPlayers);
        return true;
    }

    void OnDirectInput8Create(dsr::SdkContext& ctx) override {
        if (hooksInstalled_) {
            return;
        }
        hooksInstalled_ = true;

        if (auto* gdm = GetGameDataMan(); gdm != nullptr) {
            DSR_LOG_INFO("session16p", "GameDataMan already constructed (%p); expanding in-place", gdm);
            ExpandGameDataMan(gdm);
        }

        if (auto sessAddr = dsr::mem::TryRead<std::uintptr_t>(
                dsr::mem::Rebase(dsr::addr::globals::FrpgSessionManagerImpPtr));
            sessAddr && *sessAddr != 0) {
            PatchSessionManagerCaps(reinterpret_cast<std::uint8_t*>(*sessAddr));
        }

        if (auto wcmAddr = dsr::mem::TryRead<std::uintptr_t>(
                dsr::mem::Rebase(dsr::addr::globals::WorldChrManImpPtr));
            wcmAddr && *wcmAddr != 0) {
            auto* pool = reinterpret_cast<WorldChrManSlotPool*>(*wcmAddr + 0x38);
            if (pool->used == 0 && pool->capacity < static_cast<std::int32_t>(g_state.targetTotalPlayers)) {
                DSR_LOG_INFO("session16p", "WorldChrManImp already constructed (0x%llx, cap=%d); expanding remote pool",
                    static_cast<unsigned long long>(*wcmAddr), pool->capacity);
                ExpandWorldChrManRemotePool(pool, false);
            }
        }

        auto addHook = [&](const char* label, std::uintptr_t va, auto detour, auto* orig) {
            ctx.hooks.Create(label, dsr::mem::Rebase(va), detour, orig);
        };

        addHook("GameDataMan_Ctor", dsr::addr::funcs::GameDataMan_Ctor, &Hook_GameDataMan_Ctor, &g_origGdmCtor);
        addHook("GameDataMan_Dtor", dsr::addr::funcs::GameDataMan_Dtor, &Hook_GameDataMan_Dtor, &g_origGdmDtor);
        addHook("FrpgSessionManagerImp_Ctor", dsr::addr::funcs::FrpgSessionManagerImp_Ctor, &Hook_SessionManager_Ctor, &g_origSessionCtor);
        addHook("WorldChrMan_AllocRemotePool", dsr::addr::funcs::WorldChrMan_AllocRemotePool, &Hook_WorldChrMan_AllocRemotePool, &g_origAllocRemotePool);

        addHook("GameDataMan_GetGuestSlot", dsr::addr::funcs::GameDataMan_GetGuestSlot, &Hook_GetGuestSlot, &g_origGetGuestSlot);
        addHook("GameDataMan_FindByPlayerId", dsr::addr::funcs::GameDataMan_FindByPlayerId, &Hook_FindByPlayerId, &g_origFindByPlayerId);
        addHook("GameDataMan_FindByIdWithFlag", dsr::addr::funcs::GameDataMan_FindByIdWithFlag, &Hook_FindByPlayerIdWithFlag, &g_origFindByIdWithFlag);
        addHook("GameDataMan_GetByOnlineId", dsr::addr::funcs::GameDataMan_GetByOnlineId, &Hook_GetByOnlineId, &g_origGetByOnlineId);
        addHook("GameDataMan_FindFreeGuestSlot", dsr::addr::funcs::GameDataMan_FindFreeGuestSlot, &Hook_FindFreeGuestSlot, &g_origFindFreeSlot);
        addHook("GameDataMan_ClaimGuestSlot", dsr::addr::funcs::GameDataMan_ClaimGuestSlot, &Hook_ClaimGuestSlot, &g_origClaimSlot);
        addHook("GameDataMan_FreeGuestSlot", dsr::addr::funcs::GameDataMan_FreeGuestSlot, &Hook_FreeGuestSlot, &g_origFreeSlot);
        addHook("GameDataMan_SetGuestBit1", dsr::addr::funcs::GameDataMan_SetGuestBit1, &Hook_SetGuestBit1, &g_origSetBit1);
        addHook("GameDataMan_SetGuestBit2", dsr::addr::funcs::GameDataMan_SetGuestBit2, &Hook_SetGuestBit2, &g_origSetBit2);
        addHook("GameDataMan_SetGuestBit3", dsr::addr::funcs::GameDataMan_SetGuestBit3, &Hook_SetGuestBit3, &g_origSetBit3);
        addHook("GameDataMan_SetGuestBit4", dsr::addr::funcs::GameDataMan_SetGuestBit4, &Hook_SetGuestBit4, &g_origSetBit4);
        addHook("GameDataMan_IsGuestSlotReady", dsr::addr::funcs::GameDataMan_IsGuestSlotReady, &Hook_IsGuestSlotReady, &g_origIsReady);
        addHook("GameDataMan_SetExtraFlagThis", dsr::addr::funcs::GameDataMan_SetExtraFlagById, &Hook_SetExtraFlagThis, &g_origSetExtraThis);
        addHook("GameDataMan_GetExtraFlagThis", dsr::addr::funcs::GameDataMan_GetExtraFlagById, &Hook_GetExtraFlagThis, &g_origGetExtraThis);
        addHook("GameDataMan_SetExtraFlagGlobal", dsr::addr::funcs::GameDataMan_SetExtraFlagGlobal, &Hook_SetExtraFlagGlobal, &g_origSetExtraGlobal);
        addHook("GameDataMan_GetExtraFlagGlobal", dsr::addr::funcs::GameDataMan_GetExtraFlagGlobal, &Hook_GetExtraFlagGlobal, &g_origGetExtraGlobal);

        if (ctx.config.GetBool("session_16p", "p2p_bridge", true)) {
            addHook("SessionTransport_OnlineReady", dsr::addr::funcs::SessionTransport_OnlineReady,
                &Hook_SessionOnlineReady, &g_origOnlineReady);
            InstallSteamNetworkingBridge(ctx);
        }

        ctx.hooks.EnableAll();
    }

    void OnUnload(dsr::SdkContext&) override {
        DestroyExpandedGuestArray(GetGameDataMan());
    }

private:
    bool hooksInstalled_ = false;
};

DSR_REGISTER_MOD(Session16pMod);

} // namespace
