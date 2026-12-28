#include "dsr_sdk/memory.hpp"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace dsr::mem {

namespace {

bool IsReadableProtect(DWORD protect) {
    if ((protect & PAGE_GUARD) != 0 || (protect & PAGE_NOACCESS) != 0) {
        return false;
    }
    const DWORD baseProtect = protect & 0xFF;
    return baseProtect == PAGE_READONLY ||
           baseProtect == PAGE_READWRITE ||
           baseProtect == PAGE_WRITECOPY ||
           baseProtect == PAGE_EXECUTE_READ ||
           baseProtect == PAGE_EXECUTE_READWRITE ||
           baseProtect == PAGE_EXECUTE_WRITECOPY;
}

bool IsRangeReadable(std::uintptr_t address, std::size_t size) {
    if (address == 0 || size == 0) {
        return false;
    }
    std::uintptr_t cur = address;
    const std::uintptr_t end = address + size;
    if (end < address) {
        return false;
    }

    while (cur < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) == 0) {
            return false;
        }
        if (mbi.State != MEM_COMMIT || !IsReadableProtect(mbi.Protect)) {
            return false;
        }
        const std::uintptr_t regionEnd =
            reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (regionEnd <= cur) {
            return false;
        }
        cur = regionEnd;
    }
    return true;
}

struct PatternByte {
    std::uint8_t value = 0;
    bool wildcard = false;
};

bool ParseIdaPattern(std::string_view pattern, std::vector<PatternByte>& out) {
    out.clear();
    std::size_t i = 0;
    while (i < pattern.size()) {
        while (i < pattern.size() && std::isspace(static_cast<unsigned char>(pattern[i]))) {
            ++i;
        }
        if (i >= pattern.size()) {
            break;
        }
        if (pattern[i] == '?') {
            while (i < pattern.size() && pattern[i] == '?') {
                ++i;
            }
            out.push_back(PatternByte{0, true});
            continue;
        }
        if (i + 1 >= pattern.size()) {
            return false;
        }
        auto hexVal = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
            if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
            return -1;
        };
        const int hi = hexVal(pattern[i]);
        const int lo = hexVal(pattern[i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out.push_back(PatternByte{static_cast<std::uint8_t>((hi << 4) | lo), false});
        i += 2;
    }
    return !out.empty();
}

} // namespace

std::uintptr_t MainModuleBase() {
    HMODULE mod = GetModuleHandleW(nullptr);
    return reinterpret_cast<std::uintptr_t>(mod);
}

std::size_t MainModuleSize() {
    HMODULE mod = GetModuleHandleW(nullptr);
    if (mod == nullptr) {
        return 0;
    }
    MODULEINFO mi{};
    if (!GetModuleInformation(GetCurrentProcess(), mod, &mi, sizeof(mi))) {
        return 0;
    }
    return static_cast<std::size_t>(mi.SizeOfImage);
}

bool ReadBytes(std::uintptr_t address, void* outBuffer, std::size_t size) {
    if (outBuffer == nullptr || !IsRangeReadable(address, size)) {
        return false;
    }
    std::memcpy(outBuffer, reinterpret_cast<const void*>(address), size);
    return true;
}

bool WriteBytes(std::uintptr_t address, const void* data, std::size_t size) {
    if (address == 0 || data == nullptr || size == 0) {
        return false;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(reinterpret_cast<LPVOID>(address), size, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    std::memcpy(reinterpret_cast<void*>(address), data, size);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), size);
    DWORD unused = 0;
    VirtualProtect(reinterpret_cast<LPVOID>(address), size, oldProtect, &unused);
    return true;
}

bool PatchBytes(std::uintptr_t address, std::span<const std::uint8_t> bytes) {
    return WriteBytes(address, bytes.data(), bytes.size());
}

bool FillNops(std::uintptr_t address, std::size_t count) {
    if (count == 0) {
        return true;
    }
    std::vector<std::uint8_t> nops(count, 0x90);
    return PatchBytes(address, nops);
}

std::optional<std::uintptr_t> ResolvePointerChain(
    std::uintptr_t basePointerAddress,
    std::initializer_list<std::ptrdiff_t> offsets) {
    std::uintptr_t current = basePointerAddress;
    if (current == 0) {
        return std::nullopt;
    }

    if (offsets.size() == 0) {
        return TryRead<std::uintptr_t>(current);
    }

    const std::size_t count = offsets.size();
    std::size_t idx = 0;
    for (std::ptrdiff_t off : offsets) {
        auto ptr = TryRead<std::uintptr_t>(current);
        if (!ptr || *ptr == 0) {
            return std::nullopt;
        }
        current = static_cast<std::uintptr_t>(static_cast<std::intptr_t>(*ptr) + off);
        ++idx;
        if (idx == count) {
            return current;
        }
    }
    return current;
}

std::optional<std::size_t> PatternScanBuffer(
    std::span<const std::uint8_t> haystack,
    std::string_view idaPattern) {
    std::vector<PatternByte> needle;
    if (!ParseIdaPattern(idaPattern, needle) || needle.size() > haystack.size()) {
        return std::nullopt;
    }

    const std::size_t limit = haystack.size() - needle.size();
    for (std::size_t i = 0; i <= limit; ++i) {
        bool matched = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (!needle[j].wildcard && haystack[i + j] != needle[j].value) {
                matched = false;
                break;
            }
        }
        if (matched) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::uintptr_t> PatternScan(
    std::uintptr_t start,
    std::size_t length,
    std::string_view idaPattern) {
    if (start == 0 || length == 0) {
        return std::nullopt;
    }
    std::vector<PatternByte> needle;
    if (!ParseIdaPattern(idaPattern, needle) || needle.size() > length) {
        return std::nullopt;
    }

    std::uintptr_t cur = start;
    const std::uintptr_t end = start + length;
    while (cur < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) == 0) {
            break;
        }
        const std::uintptr_t regionEnd =
            std::min(end, reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize);
        if (mbi.State == MEM_COMMIT && IsReadableProtect(mbi.Protect) && regionEnd > cur) {
            const std::size_t spanLen = regionEnd - cur;
            const std::span<const std::uint8_t> span(
                reinterpret_cast<const std::uint8_t*>(cur), spanLen);
            if (auto off = PatternScanBuffer(span, idaPattern)) {
                return cur + *off;
            }
        }
        if (regionEnd <= cur) {
            break;
        }
        cur = regionEnd;
    }
    return std::nullopt;
}

std::optional<std::uintptr_t> PatternScanMainModule(std::string_view idaPattern) {
    const auto base = MainModuleBase();
    const auto size = MainModuleSize();
    if (base == 0 || size == 0) {
        return std::nullopt;
    }
    return PatternScan(base, size, idaPattern);
}

} // namespace dsr::mem
