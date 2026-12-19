#include "data/rich_text.hpp"
#include <algorithm>
#include <cctype>

namespace ern {
namespace {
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

std::optional<std::uint8_t> hex_byte(std::string_view pair) {
    if (pair.size() != 2)
        return std::nullopt;
    const auto nibble = [](char ch) -> int {
        if (ch >= '0' && ch <= '9')
            return ch - '0';
        if (ch >= 'a' && ch <= 'f')
            return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F')
            return ch - 'A' + 10;
        return -1;
    };
    const int high = nibble(pair[0]), low = nibble(pair[1]);
    if (high < 0 || low < 0)
        return std::nullopt;
    return static_cast<std::uint8_t>((high << 4) | low);
}

std::optional<TextColor> parse_hex_color(std::string_view value) {
    if (value.size() != 7 || value.front() != '#')
        return std::nullopt;
    const auto r = hex_byte(value.substr(1, 2));
    const auto g = hex_byte(value.substr(3, 2));
    const auto b = hex_byte(value.substr(5, 2));
    if (!r || !g || !b)
        return std::nullopt;
    return TextColor{*r, *g, *b, 255};
}

std::optional<TextColor> parse_font_color(std::string_view attributes) {
    std::size_t at = 0;
    const auto is_space = [](char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (at < attributes.size()) {
        while (at < attributes.size() && is_space(attributes[at]))
            ++at;
        const std::size_t name_start = at;
        while (at < attributes.size() && !is_space(attributes[at]) && attributes[at] != '=')
            ++at;
        const auto name = attributes.substr(name_start, at - name_start);
        while (at < attributes.size() && is_space(attributes[at]))
            ++at;
        if (at >= attributes.size() || attributes[at] != '=') {
            while (at < attributes.size() && !is_space(attributes[at]))
                ++at;
            continue;
        }
        ++at;
        while (at < attributes.size() && is_space(attributes[at]))
            ++at;
        if (at >= attributes.size())
            break;
        std::string_view value;
        if (attributes[at] == '"' || attributes[at] == '\'') {
            const char quote = attributes[at++];
            const std::size_t start = at;
            while (at < attributes.size() && attributes[at] != quote)
                ++at;
            value = attributes.substr(start, at - start);
            if (at < attributes.size() && attributes[at] == quote)
                ++at;
        } else {
            const std::size_t start = at;
            while (at < attributes.size() && !is_space(attributes[at]))
                ++at;
            value = attributes.substr(start, at - start);
        }
        if (iequals(name, "color"))
            return parse_hex_color(trim(value));
    }
    return std::nullopt;
}

enum class TagAction { Literal, Ignore, Space, PushFont, PopFont };

struct ParsedTag {
    TagAction action = TagAction::Literal;
    std::optional<TextColor> color;
};

ParsedTag parse_tag(std::string_view inner) {
    inner = trim(inner);
    if (inner.empty())
        return {};
    if (inner.front() == '/') {
        const auto name = trim(inner.substr(1));
        if (iequals(name, "font"))
            return {TagAction::PopFont, std::nullopt};
        if (iequals(name, "b") || iequals(name, "i") || iequals(name, "u"))
            return {TagAction::Ignore, std::nullopt};
        return {};
    }
    if (inner.back() == '/')
        inner = trim(inner.substr(0, inner.size() - 1));
    std::size_t split = 0;
    while (split < inner.size() && std::isalpha(static_cast<unsigned char>(inner[split])))
        ++split;
    const auto name = inner.substr(0, split);
    const auto rest = inner.substr(split);
    if (!rest.empty() && rest.front() != ' ' && rest.front() != '\t' && rest.front() != '\r' &&
        rest.front() != '\n')
        return {};
    if (iequals(name, "font"))
        return {TagAction::PushFont, parse_font_color(rest)};
    if (iequals(name, "br") && trim(rest).empty())
        return {TagAction::Space, std::nullopt};
    if ((iequals(name, "b") || iequals(name, "i") || iequals(name, "u")) && trim(rest).empty())
        return {TagAction::Ignore, std::nullopt};
    return {};
}
} // namespace

RichText parse_fmg_text(std::string_view raw) {
    RichText result;
    result.plain.reserve(raw.size());
    std::vector<std::optional<TextColor>> stack;
    bool has_color = false;
    const auto emit = [&](char ch) {
        const std::optional<TextColor> active = stack.empty() ? std::nullopt : stack.back();
        if (active)
            has_color = true;
        const std::size_t pos = result.plain.size();
        result.plain.push_back(ch);
        if (!result.spans.empty() && result.spans.back().color == active)
            ++result.spans.back().length;
        else
            result.spans.push_back({pos, 1, active});
    };

    for (std::size_t i = 0; i < raw.size(); ++i) {
        const char ch = raw[i];
        if (ch == '\r') {
            if (i + 1 < raw.size() && raw[i + 1] == '\n')
                ++i;
            emit(' ');
            continue;
        }
        if (ch == '\n' || ch == '\t') {
            emit(' ');
            continue;
        }
        if (ch == '<') {
            const std::size_t close = raw.find('>', i + 1);
            const std::size_t next_open = raw.find('<', i + 1);
            if (close != std::string_view::npos &&
                (next_open == std::string_view::npos || close < next_open)) {
                const auto parsed = parse_tag(raw.substr(i + 1, close - i - 1));
                if (parsed.action != TagAction::Literal) {
                    if (parsed.action == TagAction::PushFont) {
                        const auto color = parsed.color
                                               ? parsed.color
                                               : (stack.empty() ? std::nullopt : stack.back());
                        stack.push_back(color);
                    } else if (parsed.action == TagAction::PopFont) {
                        if (!stack.empty())
                            stack.pop_back();
                    } else if (parsed.action == TagAction::Space) {
                        emit(' ');
                    }
                    i = close;
                    continue;
                }
            }
        }
        emit(ch);
    }
    if (!has_color)
        result.spans.clear();
    return result;
}
} // namespace ern
