#pragma once
#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ern {
struct TextColor {
    std::uint8_t r = 255;
    std::uint8_t g = 255;
    std::uint8_t b = 255;
    std::uint8_t a = 255;
    bool operator==(const TextColor &) const = default;
};

struct TextSpan {
    std::size_t start = 0;
    std::size_t length = 0;
    std::optional<TextColor> color;
    bool operator==(const TextSpan &) const = default;
};

struct RichTextView {
    std::string_view plain;
    std::span<const TextSpan> spans;
};

struct RichText {
    std::string plain;
    // Empty when the string has no inline color styling.
    std::vector<TextSpan> spans;

    RichTextView view() const { return {plain, spans}; }
    bool operator==(const RichText &) const = default;
};

enum class IconKind { Item, Status };
struct IconKey {
    IconKind kind;
    std::uint32_t id;
    auto operator<=>(const IconKey &) const = default;
};
struct IconAtlas {
    static constexpr unsigned int columns = 16, icon_size = 160, gutter = 2,
                                  cell_size = icon_size + gutter * 2;
    unsigned int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
};
struct GameAssets {
    std::unordered_map<std::uint32_t, std::string> item_names;
    std::unordered_map<std::int32_t, std::string> effect_names;
    std::unordered_map<std::int32_t, std::vector<TextSpan>> effect_spans;
    std::map<IconKey, unsigned int> cells;
    IconAtlas atlas;
    std::vector<std::string> warnings;
};

struct SystemFonts {
    std::vector<std::uint8_t> controls;
    std::vector<std::uint8_t> headings;
};

} // namespace ern
