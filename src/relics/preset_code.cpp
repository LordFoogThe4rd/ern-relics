#include "relics/preset_code.hpp"
#include "relics/effect_encoding.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace ern {
namespace {
constexpr std::string_view code_prefix = "ERN1-";
constexpr std::string_view crc_domain = "ERN1";
constexpr std::size_t max_import_length = 8192;
constexpr std::size_t max_name_length = 32;
constexpr std::string_view base64url_alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

bool is_ascii_whitespace(char ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; }

std::uint32_t crc32(std::string_view domain, std::span<const std::uint8_t> data) {
    std::uint32_t crc = 0xFFFFFFFFu;
    const auto update = [&crc](std::uint8_t byte) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    };
    for (const char ch : domain)
        update(static_cast<std::uint8_t>(ch));
    for (const auto byte : data)
        update(byte);
    return ~crc;
}

std::string base64url_encode(std::span<const std::uint8_t> bytes) {
    std::string out;
    out.reserve((bytes.size() * 4 + 2) / 3);
    std::size_t i = 0;
    while (i + 3 <= bytes.size()) {
        const std::uint32_t block = (static_cast<std::uint32_t>(bytes[i]) << 16) |
                                    (static_cast<std::uint32_t>(bytes[i + 1]) << 8) |
                                    static_cast<std::uint32_t>(bytes[i + 2]);
        out.push_back(base64url_alphabet[(block >> 18) & 0x3Fu]);
        out.push_back(base64url_alphabet[(block >> 12) & 0x3Fu]);
        out.push_back(base64url_alphabet[(block >> 6) & 0x3Fu]);
        out.push_back(base64url_alphabet[block & 0x3Fu]);
        i += 3;
    }
    const std::size_t remaining = bytes.size() - i;
    if (remaining == 1) {
        const std::uint32_t block = static_cast<std::uint32_t>(bytes[i]) << 16;
        out.push_back(base64url_alphabet[(block >> 18) & 0x3Fu]);
        out.push_back(base64url_alphabet[(block >> 12) & 0x3Fu]);
    } else if (remaining == 2) {
        const std::uint32_t block = (static_cast<std::uint32_t>(bytes[i]) << 16) |
                                    (static_cast<std::uint32_t>(bytes[i + 1]) << 8);
        out.push_back(base64url_alphabet[(block >> 18) & 0x3Fu]);
        out.push_back(base64url_alphabet[(block >> 12) & 0x3Fu]);
        out.push_back(base64url_alphabet[(block >> 6) & 0x3Fu]);
    }
    return out;
}

int base64url_value(char ch) {
    if (ch >= 'A' && ch <= 'Z')
        return ch - 'A';
    if (ch >= 'a' && ch <= 'z')
        return ch - 'a' + 26;
    if (ch >= '0' && ch <= '9')
        return ch - '0' + 52;
    if (ch == '-')
        return 62;
    if (ch == '_')
        return 63;
    return -1;
}

std::optional<std::vector<std::uint8_t>> base64url_decode(std::string_view text) {
    if (text.empty() || text.size() % 4 == 1)
        return std::nullopt;
    std::vector<std::uint8_t> out;
    out.reserve(text.size() * 3 / 4);
    std::size_t i = 0;
    while (i + 4 <= text.size()) {
        const int v0 = base64url_value(text[i]);
        const int v1 = base64url_value(text[i + 1]);
        const int v2 = base64url_value(text[i + 2]);
        const int v3 = base64url_value(text[i + 3]);
        if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0)
            return std::nullopt;
        const std::uint32_t block =
            (static_cast<std::uint32_t>(v0) << 18) | (static_cast<std::uint32_t>(v1) << 12) |
            (static_cast<std::uint32_t>(v2) << 6) | static_cast<std::uint32_t>(v3);
        out.push_back(static_cast<std::uint8_t>((block >> 16) & 0xFFu));
        out.push_back(static_cast<std::uint8_t>((block >> 8) & 0xFFu));
        out.push_back(static_cast<std::uint8_t>(block & 0xFFu));
        i += 4;
    }
    const std::size_t remaining = text.size() - i;
    if (remaining == 2) {
        const int v0 = base64url_value(text[i]);
        const int v1 = base64url_value(text[i + 1]);
        if (v0 < 0 || v1 < 0 || (v1 & 0x0F) != 0)
            return std::nullopt;
        out.push_back(static_cast<std::uint8_t>((v0 << 2) | (v1 >> 4)));
    } else if (remaining == 3) {
        const int v0 = base64url_value(text[i]);
        const int v1 = base64url_value(text[i + 1]);
        const int v2 = base64url_value(text[i + 2]);
        if (v0 < 0 || v1 < 0 || v2 < 0 || (v2 & 0x03) != 0)
            return std::nullopt;
        const std::uint32_t block = (static_cast<std::uint32_t>(v0) << 10) |
                                    (static_cast<std::uint32_t>(v1) << 4) |
                                    (static_cast<std::uint32_t>(v2) >> 2);
        out.push_back(static_cast<std::uint8_t>((block >> 8) & 0xFFu));
        out.push_back(static_cast<std::uint8_t>(block & 0xFFu));
    }
    return out;
}

void write_varint(std::vector<std::uint8_t> &out, std::uint32_t value) {
    while (value >= 0x80u) {
        out.push_back(static_cast<std::uint8_t>((value & 0x7Fu) | 0x80u));
        value >>= 7;
    }
    out.push_back(static_cast<std::uint8_t>(value));
}

std::optional<std::uint32_t> read_varint(std::span<const std::uint8_t> data, std::size_t &offset) {
    std::uint32_t value = 0;
    for (unsigned shift = 0; shift < 35; shift += 7) {
        if (offset >= data.size())
            return std::nullopt;
        const std::uint8_t byte = data[offset++];
        if (shift == 28 && (byte & 0xF0u) != 0)
            return std::nullopt;
        if (shift > 0 && byte == 0)
            return std::nullopt;
        value |= static_cast<std::uint32_t>(byte & 0x7Fu) << shift;
        if ((byte & 0x80u) == 0)
            return value;
    }
    return std::nullopt;
}

bool has_any_template(const Preset &preset) {
    return std::any_of(preset.slots.begin(), preset.slots.end(), [](const auto &slot) {
        if (!slot)
            return false;
        const auto fields = encode_effects(*slot);
        return std::any_of(fields.begin(), fields.end(), [](auto id) { return id != UINT32_MAX; });
    });
}
} // namespace

std::optional<std::string> encode_preset_code(const Preset &preset, std::string_view name) {
    if (!name.empty() && !valid_preset_name(name))
        return std::nullopt;
    std::uint8_t slot_mask = 0;
    std::array<std::uint8_t, relic_slot_count> row_masks{};
    std::array<EncodedEffects, relic_slot_count> encoded_slots{};
    for (std::size_t i = 0; i < relic_slot_count; ++i) {
        if (!preset.slots[i])
            continue;
        encoded_slots[i] = encode_effects(*preset.slots[i]);
        std::uint8_t mask = 0;
        for (std::size_t j = 0; j < encoded_slots[i].size(); ++j)
            if (encoded_slots[i][j] != UINT32_MAX)
                mask |= static_cast<std::uint8_t>(1u << j);
        if (mask != 0) {
            slot_mask |= static_cast<std::uint8_t>(1u << i);
            row_masks[i] = mask;
        }
    }
    if (slot_mask == 0)
        return std::nullopt;
    std::vector<std::uint8_t> payload;
    payload.reserve(1 + name.size() + 1 + relic_slot_count * 25 + 4);
    payload.push_back(static_cast<std::uint8_t>(name.size()));
    for (const char ch : name)
        payload.push_back(static_cast<std::uint8_t>(ch));
    payload.push_back(slot_mask);
    for (std::size_t i = 0; i < relic_slot_count; ++i) {
        if ((slot_mask & (1u << i)) == 0)
            continue;
        payload.push_back(row_masks[i]);
        for (std::size_t j = 0; j < encoded_slots[i].size(); ++j)
            if ((row_masks[i] & (1u << j)) != 0)
                write_varint(payload, encoded_slots[i][j]);
    }
    const std::uint32_t checksum = crc32(crc_domain, payload);
    for (unsigned shift = 0; shift < 32; shift += 8)
        payload.push_back(static_cast<std::uint8_t>((checksum >> shift) & 0xFFu));
    return std::string(code_prefix) + base64url_encode(payload);
}

std::variant<PresetCode, PresetCodeError> decode_preset_code(std::string_view text) {
    if (text.size() > max_import_length)
        return PresetCodeError::InvalidFormat;
    while (!text.empty() && is_ascii_whitespace(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && is_ascii_whitespace(text.back()))
        text.remove_suffix(1);
    if (text.empty())
        return PresetCodeError::Empty;
    if (text.front() == '{') {
        const auto parsed = parse_preset(text);
        if (!parsed)
            return PresetCodeError::InvalidFormat;
        if (!has_any_template(*parsed))
            return PresetCodeError::EmptyPreset;
        return PresetCode{{}, *parsed};
    }
    std::string cleaned;
    cleaned.reserve(text.size());
    for (const char ch : text)
        if (!is_ascii_whitespace(ch))
            cleaned.push_back(ch);
    const std::string_view view(cleaned);
    if (!view.starts_with("ERN"))
        return PresetCodeError::InvalidFormat;
    const auto dash = view.find('-', 3);
    if (dash == std::string_view::npos || dash == 3)
        return PresetCodeError::InvalidFormat;
    const auto version = view.substr(3, dash - 3);
    if (!std::all_of(version.begin(), version.end(),
                     [](char ch) { return ch >= '0' && ch <= '9'; }))
        return PresetCodeError::InvalidFormat;
    if (version != "1")
        return PresetCodeError::UnsupportedVersion;
    const auto decoded = base64url_decode(view.substr(dash + 1));
    if (!decoded || decoded->size() < 6)
        return PresetCodeError::InvalidFormat;
    const std::span<const std::uint8_t> payload(decoded->data(), decoded->size() - 4);
    const std::size_t crc_offset = decoded->size() - 4;
    const std::uint32_t expected_crc =
        static_cast<std::uint32_t>((*decoded)[crc_offset]) |
        (static_cast<std::uint32_t>((*decoded)[crc_offset + 1]) << 8) |
        (static_cast<std::uint32_t>((*decoded)[crc_offset + 2]) << 16) |
        (static_cast<std::uint32_t>((*decoded)[crc_offset + 3]) << 24);
    if (crc32(crc_domain, payload) != expected_crc)
        return PresetCodeError::ChecksumMismatch;
    std::size_t offset = 0;
    const std::uint8_t name_length = payload[offset++];
    if (name_length > max_name_length || offset + name_length >= payload.size())
        return PresetCodeError::InvalidFormat;
    std::string name(reinterpret_cast<const char *>(payload.data() + offset), name_length);
    offset += name_length;
    if (!name.empty() && !valid_preset_name(name))
        return PresetCodeError::InvalidName;
    const std::uint8_t slot_mask = payload[offset++];
    if ((slot_mask & 0xC0u) != 0)
        return PresetCodeError::InvalidFormat;
    if (slot_mask == 0)
        return PresetCodeError::EmptyPreset;
    Preset preset{};
    for (std::size_t i = 0; i < relic_slot_count; ++i) {
        if ((slot_mask & (1u << i)) == 0)
            continue;
        if (offset >= payload.size())
            return PresetCodeError::InvalidFormat;
        const std::uint8_t row_mask = payload[offset++];
        if ((row_mask & 0xC0u) != 0 || row_mask == 0)
            return PresetCodeError::InvalidFormat;
        EncodedEffects fields{};
        fields.fill(UINT32_MAX);
        for (std::size_t j = 0; j < fields.size(); ++j) {
            if ((row_mask & (1u << j)) == 0)
                continue;
            const auto id = read_varint(payload, offset);
            if (!id || *id == UINT32_MAX)
                return PresetCodeError::InvalidFormat;
            fields[j] = *id;
        }
        preset.slots[i] = decode_effects(fields);
    }
    if (offset != payload.size())
        return PresetCodeError::InvalidFormat;
    return PresetCode{std::move(name), preset};
}
} // namespace ern
