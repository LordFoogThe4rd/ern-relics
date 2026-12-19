#include "support/check.hpp"
#include "support/memory_fixture.hpp"
#include "support/synthetic_rules.hpp"
#include "relics/preset.hpp"
#include "relics/preset_code.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace {
std::string craft_v1_code(std::span<const std::uint8_t> payload) {
    constexpr std::string_view domain = "ERN1";
    constexpr std::string_view alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::uint32_t crc = 0xFFFFFFFFu;
    const auto update = [&crc](std::uint8_t byte) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    };
    for (const char ch : domain)
        update(static_cast<std::uint8_t>(ch));
    for (const auto byte : payload)
        update(byte);
    crc = ~crc;
    std::vector<std::uint8_t> bytes(payload.begin(), payload.end());
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::uint8_t>((crc >> shift) & 0xFFu));
    std::string out = "ERN1-";
    std::size_t i = 0;
    while (i + 3 <= bytes.size()) {
        const std::uint32_t block = (static_cast<std::uint32_t>(bytes[i]) << 16) |
                                    (static_cast<std::uint32_t>(bytes[i + 1]) << 8) |
                                    static_cast<std::uint32_t>(bytes[i + 2]);
        out.push_back(alphabet[(block >> 18) & 0x3Fu]);
        out.push_back(alphabet[(block >> 12) & 0x3Fu]);
        out.push_back(alphabet[(block >> 6) & 0x3Fu]);
        out.push_back(alphabet[block & 0x3Fu]);
        i += 3;
    }
    const std::size_t rem = bytes.size() - i;
    if (rem == 1) {
        const std::uint32_t block = static_cast<std::uint32_t>(bytes[i]) << 16;
        out.push_back(alphabet[(block >> 18) & 0x3Fu]);
        out.push_back(alphabet[(block >> 12) & 0x3Fu]);
    } else if (rem == 2) {
        const std::uint32_t block = (static_cast<std::uint32_t>(bytes[i]) << 16) |
                                    (static_cast<std::uint32_t>(bytes[i + 1]) << 8);
        out.push_back(alphabet[(block >> 18) & 0x3Fu]);
        out.push_back(alphabet[(block >> 12) & 0x3Fu]);
        out.push_back(alphabet[(block >> 6) & 0x3Fu]);
    }
    return out;
}
} // namespace

using test::Fixture;
using test::require;

int main() {
    return test::run("preset format, staging and names", [] {
        ern::RelicValidator validator{synthetic_rules()};
        const ern::RuleContext context = ern::DlcState::Unknown;
        const ern::Effects original{
            {7000401, UINT32_MAX}, {7000602, UINT32_MAX}, {7001802, UINT32_MAX}};
        const ern::Effects edited{
            {7000400, UINT32_MAX}, {7000602, UINT32_MAX}, {7001802, UINT32_MAX}};
        const ern::Effects boss_effects{
            {10000, UINT32_MAX}, {7000602, UINT32_MAX}, {7001802, UINT32_MAX}};
        Fixture writable;
        writable.put(Fixture::base + 0x300C, std::uint32_t(0x80002710u));
        auto live = std::get<ern::RelicSnapshot>(
                        ern::read_equipped(writable.reader(), writable.roots, 0x2F4))
                        .relics;
        live = std::get<ern::RelicSnapshot>(
                   ern::read_equipped(writable.reader(), writable.roots, 0x2F4))
                   .relics;
        const ern::Preset lock_test{{original, edited, original}};
        const auto before_staging = writable.bytes;
        const auto staged = ern::stage_preset(lock_test, live, validator, context);
        require(!staged.drafts.slots[0] && staged.drafts.slots[1] && staged.drafts.slots[2],
                "Preset staged effects for a locked destination");
        require(writable.bytes == before_staging,
                "Staging a preset wrote memory or created an item");
        const auto captured = ern::capture_preset(live, validator, context);
        require(!captured.slots[0] && captured.slots[1] && captured.slots[2],
                "Preset captured an owned unique relic");
        require(ern::parse_preset(ern::serialize_preset(captured)) == captured,
                "Omitted preset slots did not round-trip");
        ern::Preset invalid_templates{{boss_effects, original, std::nullopt}};
        Fixture template_destination;
        const auto template_live =
            std::get<ern::RelicSnapshot>(ern::read_equipped(template_destination.reader(),
                                                            template_destination.roots, 0x2F4))
                .relics;
        const auto rejected_template =
            ern::stage_preset(invalid_templates, template_live, validator, context);
        require(!rejected_template.drafts.slots[0],
                "Boss-only effects were staged on a normal relic");
        const ern::Preset forced_templates{{boss_effects, boss_effects, std::nullopt}};
        const auto forced_stage =
            ern::stage_preset(forced_templates, live, validator, context, true);
        require(forced_stage.drafts.slots[1] && *forced_stage.drafts.slots[1] == boss_effects &&
                    !forced_stage.drafts.slots[0],
                "Invalid preset mode dropped an invalid slot or staged a locked relic");
        auto forced_live = live;
        forced_live.slots[1]->effects = boss_effects;
        const auto forced_capture = ern::capture_preset(forced_live, validator, context, true);
        require(forced_capture.slots[1] && *forced_capture.slots[1] == boss_effects &&
                    !forced_capture.slots[0],
                "Invalid preset capture kept a locked relic or dropped invalid effects");
        const auto unknown_stage = ern::stage_preset(lock_test, live, validator,
                                                     ern::UnknownRules{"Mismatched regulation"});
        require(!unknown_stage.drafts.slots[0] && !unknown_stage.drafts.slots[1] &&
                    !unknown_stage.drafts.slots[2],
                "Preset ignored unavailable rules");
        const ern::Preset preset{{original, edited, original}};
        const auto serialized = ern::serialize_preset(preset);
        require(ern::parse_preset(serialized) == preset, "Preset did not round-trip");
        require(!ern::parse_preset(serialized + "junk"), "Trailing preset data accepted");
        auto invalid_preset = serialized;
        invalid_preset.replace(invalid_preset.find("7000401"), 7, "4294967296");
        require(!ern::parse_preset(invalid_preset), "Overflowing effect ID accepted");
        const ern::Preset format_fixture{{ern::Effects{{1, 4}, {2, 5}, {3, 6}}}};
        constexpr std::string_view format_text =
            "{\"effects\":[[1,2,3,4,5,6],null,null,null,null,null]}\n";
        require(ern::serialize_preset(format_fixture) == format_text,
                "Preset output did not match the unversioned format");
        require(ern::parse_preset(format_text) == format_fixture,
                "Unversioned preset did not load");
        require(!ern::parse_preset("{\"effects\":[null,null,null]}"),
                "Preset with fewer than six slots accepted");
        require(!ern::parse_preset("{\"effects\":[[1,2,3],null,null,null,null,null]}"),
                "Preset with fewer than six effect and curse IDs accepted");
        require(ern::valid_preset_name("my-build_2") && ern::valid_preset_name("Katana Ironeye") &&
                    ern::valid_preset_name("COM10") && ern::valid_preset_name("LPT10") &&
                    ern::valid_preset_name("CON-build") && ern::valid_preset_name("NUL_backup") &&
                    ern::valid_preset_name("two  spaces") &&
                    ern::valid_preset_name(std::string(32, 'a')) &&
                    !ern::valid_preset_name(std::string(33, 'a')) &&
                    !ern::valid_preset_name("../outside") && !ern::valid_preset_name(" leading") &&
                    !ern::valid_preset_name("trailing ") && !ern::valid_preset_name("   ") &&
                    !ern::valid_preset_name("tab\tname") && !ern::valid_preset_name("bad/name") &&
                    !ern::valid_preset_name("bad\\name") && !ern::valid_preset_name(""),
                "Preset path validation failed");
        for (const auto *name : {"CON", "con", "CoN", "PRN", "prn", "AUX", "aux", "NUL", "nul"})
            require(!ern::valid_preset_name(name), "A reserved Windows device stem was accepted");
        for (char number = '1'; number <= '9'; ++number) {
            for (const auto *prefix : {"COM", "com", "CoM", "LPT", "lpt", "LpT"})
                require(!ern::valid_preset_name(std::string(prefix) + number),
                        "A reserved Windows port stem was accepted");
        }

        // Preset share codes: round-trip, whitespace, JSON import, and strict error handling.
        require(!ern::encode_preset_code(ern::Preset{}), "An empty preset produced a share code");
        require(!ern::encode_preset_code(ern::Preset{{ern::empty_effects}}),
                "A preset with only empty effect slots produced a share code");
        require(!ern::encode_preset_code(preset, "../bad") &&
                    !ern::encode_preset_code(preset, "CON") &&
                    !ern::encode_preset_code(preset, std::string(33, 'a')),
                "An invalid preset name produced a share code");

        ern::Preset rich_preset{};
        rich_preset.slots[0] =
            ern::Effects{{0u, UINT32_MAX}, {127u, UINT32_MAX}, {128u, UINT32_MAX}};
        rich_preset.slots[2] =
            ern::Effects{{16383u, UINT32_MAX}, {16384u, UINT32_MAX}, {UINT32_MAX, UINT32_MAX}};
        rich_preset.slots[5] =
            ern::Effects{{7000401u, 900001u}, {7000602u, 900002u}, {0xFFFFFFFEu, 900003u}};
        const auto named_code = ern::encode_preset_code(rich_preset, "Ironeye Katana_1");
        require(named_code.has_value() && named_code->starts_with("ERN1-"),
                "Named preset failed to encode with ERN1- prefix");
        const auto decoded_named = ern::decode_preset_code(*named_code);
        require(std::holds_alternative<ern::PresetCode>(decoded_named) &&
                    std::get<ern::PresetCode>(decoded_named) ==
                        ern::PresetCode{"Ironeye Katana_1", rich_preset},
                "Named preset code did not round-trip");

        const auto unnamed_code = ern::encode_preset_code(rich_preset);
        require(unnamed_code.has_value(), "Unnamed preset failed to encode");
        const auto decoded_unnamed = ern::decode_preset_code(*unnamed_code);
        require(std::holds_alternative<ern::PresetCode>(decoded_unnamed) &&
                    std::get<ern::PresetCode>(decoded_unnamed) == ern::PresetCode{"", rich_preset},
                "Unnamed preset code did not round-trip");

        // Embedded and surrounding whitespace is tolerated for forum/chat copy-paste.
        const std::string wrapped_code =
            "  \r\n" + named_code->substr(0, 12) + "\n\t " + named_code->substr(12) + " \n";
        const auto decoded_wrapped = ern::decode_preset_code(wrapped_code);
        require(std::holds_alternative<ern::PresetCode>(decoded_wrapped) &&
                    std::get<ern::PresetCode>(decoded_wrapped) ==
                        ern::PresetCode{"Ironeye Katana_1", rich_preset},
                "Wrapped preset code failed to decode");

        // Empty all-UINT32_MAX slot is normalized to omitted on encode.
        auto with_empty_slot = rich_preset;
        with_empty_slot.slots[1] = ern::empty_effects;
        const auto normalized_code = ern::encode_preset_code(with_empty_slot, "Normalized");
        require(normalized_code.has_value() &&
                    std::get<ern::PresetCode>(ern::decode_preset_code(*normalized_code)) ==
                        ern::PresetCode{"Normalized", rich_preset},
                "Preset code did not normalize an all-empty slot");

        // Raw preset JSON paste is accepted as an unnamed import.
        const auto decoded_json = ern::decode_preset_code(ern::serialize_preset(rich_preset));
        require(std::holds_alternative<ern::PresetCode>(decoded_json) &&
                    std::get<ern::PresetCode>(decoded_json) == ern::PresetCode{"", rich_preset},
                "Raw preset JSON did not decode through preset code import");
        require(std::get<ern::PresetCodeError>(ern::decode_preset_code(
                    ern::serialize_preset(ern::Preset{}))) == ern::PresetCodeError::EmptyPreset,
                "Empty preset JSON did not report EmptyPreset");
        require(std::get<ern::PresetCodeError>(ern::decode_preset_code("{\"effects\":bad}")) ==
                    ern::PresetCodeError::InvalidFormat,
                "Invalid JSON did not report InvalidFormat");

        // Format, version, and checksum error categories.
        require(std::get<ern::PresetCodeError>(ern::decode_preset_code("  \t\r\n ")) ==
                    ern::PresetCodeError::Empty,
                "Whitespace input did not report Empty");
        require(std::get<ern::PresetCodeError>(ern::decode_preset_code(std::string(8193, 'A'))) ==
                    ern::PresetCodeError::InvalidFormat,
                "Oversized input was not rejected");
        require(std::get<ern::PresetCodeError>(ern::decode_preset_code("ERN2-AAAAAAAA")) ==
                        ern::PresetCodeError::UnsupportedVersion &&
                    std::get<ern::PresetCodeError>(ern::decode_preset_code("ERN99-AAAAAAAA")) ==
                        ern::PresetCodeError::UnsupportedVersion,
                "Future preset code version did not report UnsupportedVersion");
        for (const auto *bad : {"HELLO-AAAAAAAA", "ERN-AAAAAAAA", "ERNv1-AAAAAAAA", "ERN1-",
                                "ERN1-A", "ERN1-AAAA====", "ERN1-AAAA+AAA", "ERN1-AAAA/AAA"})
            require(std::get<ern::PresetCodeError>(ern::decode_preset_code(bad)) ==
                        ern::PresetCodeError::InvalidFormat,
                    "Malformed preset code was not rejected with InvalidFormat");

        // Flipping a payload character breaks the CRC-32 checksum.
        std::string corrupted = *named_code;
        corrupted[8] = corrupted[8] == 'A' ? 'B' : 'A';
        require(std::get<ern::PresetCodeError>(ern::decode_preset_code(corrupted)) ==
                    ern::PresetCodeError::ChecksumMismatch,
                "Corrupted preset code did not report ChecksumMismatch");

        // Non-zero trailing unused bits in base64url are rejected before CRC.
        const auto single_slot_code = ern::encode_preset_code(ern::Preset{
            {ern::Effects{{1u, UINT32_MAX}, {UINT32_MAX, UINT32_MAX}, {UINT32_MAX, UINT32_MAX}}}});
        require(single_slot_code.has_value(), "Single-slot preset failed to encode");
        // 8 bytes -> 11 base64 chars (rem=2, final char carries 2 unused low bits).
        std::string non_canonical_b64 = *single_slot_code;
        const std::size_t payload_len = non_canonical_b64.size() - 5;
        require(payload_len % 4 == 3, "Expected 3-char trailing base64 quantum for 8-byte fixture");
        // 'A'..'Z' starts at 0; flip the lowest bit (unused) of the final char.
        non_canonical_b64.back() = non_canonical_b64.back() == 'A' ? 'B' : 'A';
        const auto b64_check = ern::decode_preset_code(non_canonical_b64);
        require(std::holds_alternative<ern::PresetCodeError>(b64_check),
                "Mutated trailing base64 char was accepted");

        // Crafted valid-CRC payloads exercising every structural validation check.
        const auto expect_err = [](std::initializer_list<std::uint8_t> bytes,
                                   ern::PresetCodeError expected, const char *message) {
            const std::vector<std::uint8_t> buf(bytes);
            const auto result = ern::decode_preset_code(craft_v1_code(buf));
            require(std::holds_alternative<ern::PresetCodeError>(result) &&
                        std::get<ern::PresetCodeError>(result) == expected,
                    message);
        };
        expect_err({0, 0}, ern::PresetCodeError::EmptyPreset,
                   "Zero slot mask did not report EmptyPreset");
        expect_err({0, 0x41, 1, 1}, ern::PresetCodeError::InvalidFormat,
                   "Reserved slot mask bit was accepted");
        expect_err({0, 1, 0}, ern::PresetCodeError::InvalidFormat, "Zero row mask was accepted");
        expect_err({0, 1, 0x41, 1}, ern::PresetCodeError::InvalidFormat,
                   "Reserved row mask bit was accepted");
        expect_err({33, 'a', 1, 1, 1}, ern::PresetCodeError::InvalidFormat,
                   "Overlong name length was accepted");
        expect_err({3, 'C', 'O', 'N', 1, 1, 1}, ern::PresetCodeError::InvalidName,
                   "Reserved Windows device name in code was accepted");
        expect_err({0, 1, 1, 0x80, 0x00}, ern::PresetCodeError::InvalidFormat,
                   "Overlong varint was accepted");
        expect_err({0, 1, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0x10}, ern::PresetCodeError::InvalidFormat,
                   "Overflowing uint32 varint was accepted");
        expect_err({0, 1, 1, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F}, ern::PresetCodeError::InvalidFormat,
                   "Sentinel UINT32_MAX effect ID was accepted");
        expect_err({0, 1, 1, 1, 0}, ern::PresetCodeError::InvalidFormat,
                   "Trailing payload byte was accepted");
    });
}
