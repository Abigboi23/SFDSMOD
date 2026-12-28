#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace dsr::mem {

/// Default fixed image base observed in DarkSoulsRemastered.exe PE header.
inline constexpr std::uintptr_t kExpectedImageBase = 0x140000000ULL;

/// Returns the base address and size of the host process's main module.
std::uintptr_t MainModuleBase();
std::size_t MainModuleSize();

/// Translates an absolute VA (assuming kExpectedImageBase = 0x140000000) to the live process address.
inline std::uintptr_t Rebase(std::uintptr_t staticVa) {
    const auto base = MainModuleBase();
    if (base == 0) {
        return staticVa;
    }
    return (staticVa - kExpectedImageBase) + base;
}

bool ReadBytes(std::uintptr_t address, void* outBuffer, std::size_t size);
bool WriteBytes(std::uintptr_t address, const void* data, std::size_t size);
bool PatchBytes(std::uintptr_t address, std::span<const std::uint8_t> bytes);
bool FillNops(std::uintptr_t address, std::size_t count);

/// Safe memory read (returns std::nullopt if unreadable or null).
template <typename T>
std::optional<T> TryRead(std::uintptr_t address) {
    if (address == 0) {
        return std::nullopt;
    }
    T value{};
    if (!ReadBytes(address, &value, sizeof(T))) {
        return std::nullopt;
    }
    return value;
}

/// Resolves a multi-level pointer chain: *(base) + off0 -> *() + off1 -> ...
/// The final offset is added without dereferencing the result.
std::optional<std::uintptr_t> ResolvePointerChain(
    std::uintptr_t basePointerAddress,
    std::initializer_list<std::ptrdiff_t> offsets);

/// Parses an IDA-style byte pattern such as "48 8B 05 ?? ?? ?? ?? 48 85 C0"
/// and searches [start, start + length).
std::optional<std::uintptr_t> PatternScan(
    std::uintptr_t start,
    std::size_t length,
    std::string_view idaPattern);

/// Convenience overload scanning the host process's main module.
std::optional<std::uintptr_t> PatternScanMainModule(std::string_view idaPattern);

/// Pure-buffer pattern scanner (useful for unit tests and offline PE buffers).
std::optional<std::size_t> PatternScanBuffer(
    std::span<const std::uint8_t> haystack,
    std::string_view idaPattern);

} // namespace dsr::mem
