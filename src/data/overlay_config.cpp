#include "data/overlay_config.hpp"
#include <algorithm>
#include <charconv>

namespace ern {
namespace {
constexpr int vk_f1 = 0x70;

char ascii_lower(char ch) {
    return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
}

bool iequals(std::string_view left, std::string_view right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(),
                      [](char a, char b) { return ascii_lower(a) == ascii_lower(b); });
}

std::string_view trim(std::string_view text) {
    const auto is_space = [](char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (!text.empty() && is_space(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && is_space(text.back()))
        text.remove_suffix(1);
    return text;
}
} // namespace

std::optional<int> parse_hotkey(std::string_view text) {
    text = trim(text);
    if (text.size() < 2 || text.size() > 3 || (text.front() != 'F' && text.front() != 'f'))
        return std::nullopt;
    const auto digits = text.substr(1);
    if (digits.front() == '0')
        return std::nullopt;
    int number = 0;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), number, 10);
    if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || number < 1 ||
        number > 24)
        return std::nullopt;
    return vk_f1 + (number - 1);
}

std::optional<bool> parse_ini_bool(std::string_view text) {
    text = trim(text);
    if (iequals(text, "true") || text == "1" || iequals(text, "yes") || iequals(text, "on"))
        return true;
    if (iequals(text, "false") || text == "0" || iequals(text, "no") || iequals(text, "off"))
        return false;
    return std::nullopt;
}
} // namespace ern
