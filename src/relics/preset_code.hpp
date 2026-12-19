#pragma once

#include "relics/preset.hpp"
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace ern {
struct PresetCode {
    std::string name;
    Preset preset;
    bool operator==(const PresetCode &) const = default;
};

enum class PresetCodeError {
    Empty,
    UnsupportedVersion,
    InvalidFormat,
    ChecksumMismatch,
    InvalidName,
    EmptyPreset,
};

std::optional<std::string> encode_preset_code(const Preset &preset, std::string_view name = {});
std::variant<PresetCode, PresetCodeError> decode_preset_code(std::string_view text);
} // namespace ern
