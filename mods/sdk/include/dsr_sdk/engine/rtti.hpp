#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dsr::rtti {

/// Reads MSVC x64 RTTI CompleteObjectLocator + TypeDescriptor from an object's
/// vptr[-1] and returns the raw mangled RTTI name (e.g. ".?AVWorldChrManImp@NS_FRPG@@"),
/// or std::nullopt if the object does not have a valid readable RTTI descriptor.
std::optional<std::string> GetRawTypeName(const void* instance);

/// Checks whether the object's dynamic MSVC RTTI name contains `substring`.
bool TypeNameContains(const void* instance, std::string_view substring);

} // namespace dsr::rtti
