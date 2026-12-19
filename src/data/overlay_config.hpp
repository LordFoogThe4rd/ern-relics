#pragma once

#include <optional>
#include <string_view>

namespace ern {
// Accept F1-F24 (case-insensitive).
std::optional<int> parse_hotkey(std::string_view text);
std::optional<bool> parse_ini_bool(std::string_view text);
} // namespace ern
