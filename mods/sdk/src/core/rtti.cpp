#include "dsr_sdk/engine/rtti.hpp"
#include "dsr_sdk/memory.hpp"

#include <array>
#include <cstdint>

namespace dsr::rtti {

namespace {
struct CompleteObjectLocatorX64 {
    std::uint32_t signature;        // 1 on x64 MSVC
    std::uint32_t offset;
    std::uint32_t cdOffset;
    std::uint32_t pTypeDescriptor;  // RVA from image base
    std::uint32_t pClassDescriptor; // RVA from image base
    std::uint32_t pSelf;            // RVA of this COL
};
} // namespace

std::optional<std::string> GetRawTypeName(const void* instance) {
    if (instance == nullptr) {
        return std::nullopt;
    }

    auto vptr = mem::TryRead<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(instance));
    if (!vptr || *vptr < sizeof(std::uintptr_t)) {
        return std::nullopt;
    }

    auto colPtr = mem::TryRead<std::uintptr_t>(*vptr - sizeof(std::uintptr_t));
    if (!colPtr || *colPtr == 0) {
        return std::nullopt;
    }

    auto col = mem::TryRead<CompleteObjectLocatorX64>(*colPtr);
    if (!col || col->signature != 1) {
        return std::nullopt;
    }

    const std::uintptr_t imageBase = *colPtr - col->pSelf;
    const std::uintptr_t tdAddr = imageBase + col->pTypeDescriptor;
    // x64 MSVC TypeDescriptor: 8B pVFTable, 8B spare, char name[]
    const std::uintptr_t nameAddr = tdAddr + 0x10;

    std::array<char, 256> buf{};
    if (!mem::ReadBytes(nameAddr, buf.data(), buf.size() - 1)) {
        return std::nullopt;
    }
    buf.back() = '\0';
    return std::string(buf.data());
}

bool TypeNameContains(const void* instance, std::string_view substring) {
    auto name = GetRawTypeName(instance);
    if (!name) {
        return false;
    }
    return name->find(substring) != std::string::npos;
}

} // namespace dsr::rtti
