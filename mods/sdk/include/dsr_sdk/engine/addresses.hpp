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
    inline constexpr std::uintptr_t InitWorldChrManImp       = 0x14027bf20ULL;
    inline constexpr std::uintptr_t InitFrpgNetManImp        = 0x14015dea0ULL;
    inline constexpr std::uintptr_t InitSessionManagers      = 0x1402c8730ULL;

    // Constructors
    inline constexpr std::uintptr_t WorldChrManImp_Ctor      = 0x14036d8d0ULL;
    inline constexpr std::uintptr_t FrpgSessionManagerImp_Ctor = 0x1405094e0ULL;
    inline constexpr std::uintptr_t FrpgNetManImp_Ctor       = 0x14077bbc0ULL;
    inline constexpr std::uintptr_t MsbMan_Ctor              = 0x14051dac0ULL;
} // namespace funcs

} // namespace dsr::addr
