#pragma once

#include <cstdint>

/// Verified static virtual addresses (image_base = 0x140000000) observed in
/// DarkSoulsRemastered.exe (SHA-256: a45aaa36dd2f6cc151670a639ea5547043cf38ea79ff4178b963c6ed71f98d7b).
///
/// Always rebase via dsr::mem::Rebase(va) at runtime, and never add unverified
/// offsets from other Dark Souls versions (e.g. PTDE) without verifying them first.
namespace dsr::addr {

/// Global singleton pointer slots (.data) verified from constructor/init disassembly.
namespace globals {
    // [Observed] 0x14027bf6d: mov qword ptr [0x141c77e50], rax (WorldChrManImp size 0x1f30)
    inline constexpr std::uintptr_t WorldChrManImpPtr       = 0x141c77e50ULL;

    // [Observed] 0x1402c8853: mov qword ptr [0x141c7d010], rbx (FrpgSessionManagerImp size 0x3f8)
    inline constexpr std::uintptr_t FrpgSessionManagerImpPtr = 0x141c7d010ULL;

    // [Observed] 0x14015dee5: mov qword ptr [0x141c8a9a0], rax (FrpgNetManImp size 0xbc0)
    inline constexpr std::uintptr_t FrpgNetManImpPtr         = 0x141c8a9a0ULL;

    // [Observed] 0x14051dc18: mov qword ptr [0x141c7db38], rbx (MsbMan)
    inline constexpr std::uintptr_t MsbManPtr                = 0x141c7db38ULL;

    // [Observed] 0x1407578eb: mov qword ptr [0x141c8a530], rax (GameDataMan size 0xf0)
    inline constexpr std::uintptr_t GameDataManPtr           = 0x141c8a530ULL;

    // [Observed] 0x14033ee81 / 0x140754c68: primary DLAllocator / GameHeap pointer
    inline constexpr std::uintptr_t GameHeapPtr              = 0x141b68f10ULL;

    // [Observed] 0x140808b81 / 0x140809529: TitleStep_forWin32 singleton pointer (non-null on Title Screen)
    inline constexpr std::uintptr_t TitleStepPtr             = 0x141c8b328ULL;

    // [Observed] 0x1400c5df0 / 0x1410b7ca2: SteamInterfacesContext (SteamClient/Matchmaking/Networking)
    inline constexpr std::uintptr_t SteamInterfacesPtr       = 0x141a25020ULL;
} // namespace globals

/// MSVC x64 RTTI vftable VAs (.rdata) recovered via analysis/dsr_rtti_vtables.json.
namespace vtables {
    inline constexpr std::uintptr_t WorldChrManImp           = 0x141328210ULL;
    inline constexpr std::uintptr_t PlayerIns                = 0x1413251f0ULL;
    inline constexpr std::uintptr_t PlayerCtrl               = 0x14132c258ULL;
    inline constexpr std::uintptr_t ActionCtrl               = 0x14132d318ULL;
    inline constexpr std::uintptr_t PadManipulator           = 0x14132f1e8ULL;
    inline constexpr std::uintptr_t FrpgSessionManagerImp    = 0x14136e640ULL;
    inline constexpr std::uintptr_t PartyMemberInfo          = 0x141315af0ULL;
    inline constexpr std::uintptr_t FrpgNetManImp            = 0x1413e0e48ULL;
    inline constexpr std::uintptr_t MsbMan                   = 0x141370a80ULL;
} // namespace vtables

/// Verified function entry VAs (.text[0]).
namespace funcs {
    // Singleton initialization helpers
    inline constexpr std::uintptr_t InitWorldChrManImp         = 0x14027bf20ULL;
    inline constexpr std::uintptr_t InitFrpgNetManImp          = 0x14015dea0ULL;
    inline constexpr std::uintptr_t InitSessionManagers        = 0x1402c8730ULL;
    inline constexpr std::uintptr_t InitGameDataMan            = 0x1407578b0ULL;

    // Constructors
    inline constexpr std::uintptr_t WorldChrManImp_Ctor        = 0x14036d8d0ULL;
    inline constexpr std::uintptr_t FrpgSessionManagerImp_Ctor = 0x1405094e0ULL;
    inline constexpr std::uintptr_t FrpgNetManImp_Ctor         = 0x14077bbc0ULL;
    inline constexpr std::uintptr_t MsbMan_Ctor                = 0x14051dac0ULL;
    inline constexpr std::uintptr_t GameDataMan_Ctor           = 0x140754b10ULL;
    inline constexpr std::uintptr_t GameDataMan_Dtor           = 0x140754ff0ULL;

    // Session & player slot functions
    inline constexpr std::uintptr_t SessionManager_Create         = 0x14050a740ULL;
    inline constexpr std::uintptr_t SessionManager_FindGuestSlot  = 0x14050d3b0ULL;
    inline constexpr std::uintptr_t Session_OnRemoteJoin          = 0x14028c980ULL;

    inline constexpr std::uintptr_t PlayerGameData_Ctor           = 0x1407613a0ULL;
    inline constexpr std::uintptr_t GameDataMan_GetGuestSlot      = 0x1407555d0ULL; // hardcodes index <= 4, stride 0x660
    inline constexpr std::uintptr_t GameDataMan_FindByPlayerId    = 0x140755600ULL; // hardcodes 5 guest slots
    inline constexpr std::uintptr_t GameDataMan_FindByIdWithFlag  = 0x140755680ULL; // hardcodes 5 guest slots + outIsGuest
    inline constexpr std::uintptr_t GameDataMan_GetByOnlineId     = 0x140755710ULL; // hardcodes index < 5
    inline constexpr std::uintptr_t GameDataMan_FindFreeGuestSlot = 0x1407557c0ULL; // scans +0x28[0..4]
    inline constexpr std::uintptr_t GameDataMan_ClaimGuestSlot    = 0x1407557f0ULL; // sets +0x28[slot]|=1, +0xc8[slot]=0
    inline constexpr std::uintptr_t GameDataMan_FreeGuestSlot     = 0x140755820ULL; // clears guest[slot], +0x28[slot], +0xc8[slot]
    inline constexpr std::uintptr_t GameDataMan_SetGuestBit1      = 0x140755880ULL; // +0x28[slot] bit 0x02
    inline constexpr std::uintptr_t GameDataMan_SetGuestBit2      = 0x1407558b0ULL; // +0x28[slot] bit 0x04
    inline constexpr std::uintptr_t GameDataMan_SetGuestBit3      = 0x1407558e0ULL; // +0x28[slot] bit 0x08
    inline constexpr std::uintptr_t GameDataMan_SetGuestBit4      = 0x140755910ULL; // +0x28[slot] bit 0x10
    inline constexpr std::uintptr_t GameDataMan_IsGuestSlotReady  = 0x140755940ULL; // +0x28[slot] == 0x1f
    inline constexpr std::uintptr_t GameDataMan_SetExtraFlagById  = 0x140758e90ULL; // +0xc8[slot] = 1 (this, playerId)
    inline constexpr std::uintptr_t GameDataMan_GetExtraFlagById  = 0x140758ee0ULL; // +0xc8[slot] (this, playerId)
    inline constexpr std::uintptr_t GameDataMan_SetExtraFlagGlobal = 0x140758f30ULL; // +0xc8[slot] = 1 (playerId)
    inline constexpr std::uintptr_t GameDataMan_GetExtraFlagGlobal = 0x140758f80ULL; // +0xc8[slot] (playerId)

    inline constexpr std::uintptr_t OnlineId_IsLocal              = 0x1410666a0ULL;
    inline constexpr std::uintptr_t OnlineId_Copy                 = 0x141065db0ULL;
    inline constexpr std::uintptr_t WorldChrMan_SlotEntry_Ctor    = 0x14031d4b0ULL; // constructs 0x38-byte pool entry
    inline constexpr std::uintptr_t WorldChrMan_AllocSlotPool     = 0x14033ec50ULL; // MapArea pool allocator (uses MsbRes)
    inline constexpr std::uintptr_t WorldChrMan_AllocRemotePool   = 0x14033ee60ULL; // allocates WorldChrManImp+0x38 (6 * 0x38)
    inline constexpr std::uintptr_t WorldChrMan_AllocPool2        = 0x14033ef00ULL; // allocates WorldChrManImp+0x50 (15 * 0x38)
    inline constexpr std::uintptr_t WorldChrMan_FreeSlotPool      = 0x14033efa0ULL; // frees pool->entries via GameHeap
    inline constexpr std::uintptr_t WorldChrMan_BindRemoteSlot    = 0x1403718f0ULL; // jumps into .text[8] @ 0x142a8e7b9
    inline constexpr std::uintptr_t MsbRes_GetPartCount           = 0x14051f780ULL; // returns MSB count for partType <= 0xb

    // Steamworks / DLNRD SessionTransport & SteamSessionLight
    inline constexpr std::uintptr_t SessionTransport_OnlineReady  = 0x141069370ULL;
    inline constexpr std::uintptr_t SessionTransport_Create       = 0x141070c40ULL;
    inline constexpr std::uintptr_t SessionTransport_GetMembers   = 0x1410713d0ULL;
    inline constexpr std::uintptr_t SessionTransport_IsActive     = 0x141071ad0ULL;
    inline constexpr std::uintptr_t SessionTransport_Join         = 0x141071b20ULL;
    inline constexpr std::uintptr_t SteamLobby_CreateInternal     = 0x1410876e0ULL;
    inline constexpr std::uintptr_t SteamSessionLight_CreateLobby = 0x1410b7c30ULL;
    inline constexpr std::uintptr_t SteamSessionLight_ReadP2P     = 0x1410b8750ULL;
} // namespace funcs

} // namespace dsr::addr
