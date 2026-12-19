#include "data/rich_text.hpp"
#include "support/check.hpp"

using test::require;

int main() {
    return test::run("FMG rich-text parsing, nesting, whitespace and literal fallbacks", [] {
        const auto plain = ern::parse_fmg_text("Physical Attack Up +2");
        require(plain.plain == "Physical Attack Up +2" && plain.spans.empty(),
                "Unstyled FMG text allocated color spans or changed its text");

        const auto whole =
            ern::parse_fmg_text("<font color=\"#4CE070\">Physical Attack Up +2 (5%)</font>");
        require(whole.plain == "Physical Attack Up +2 (5%)" && whole.spans.size() == 1 &&
                    whole.spans[0] ==
                        ern::TextSpan{0, whole.plain.size(), ern::TextColor{0x4C, 0xE0, 0x70, 255}},
                "Whole-string <font color> tag was not parsed accurately");

        const auto partial =
            ern::parse_fmg_text("Physical Attack +2 <FONT COLOR = '#ff9933'>(5%)</FONT>");
        require(partial.plain == "Physical Attack +2 (5%)" && partial.spans.size() == 2 &&
                    partial.spans[0] == ern::TextSpan{0, 19, std::nullopt} &&
                    partial.spans[1] == ern::TextSpan{19, 4, ern::TextColor{0xFF, 0x99, 0x33, 255}},
                "Partial-string single-quoted uppercase <font> tag failed");

        const auto nested = ern::parse_fmg_text(
            "<font color=\"#112233\">A <font color=\"#445566\">B</font> <font size=\"14\">C</font> "
            "D</font> E");
        require(nested.plain == "A B C D E" && nested.spans.size() == 4 &&
                    nested.spans[0] == ern::TextSpan{0, 2, ern::TextColor{0x11, 0x22, 0x33, 255}} &&
                    nested.spans[1] == ern::TextSpan{2, 1, ern::TextColor{0x44, 0x55, 0x66, 255}} &&
                    nested.spans[2] == ern::TextSpan{3, 4, ern::TextColor{0x11, 0x22, 0x33, 255}} &&
                    nested.spans[3] == ern::TextSpan{7, 2, std::nullopt},
                "Nested <font> color stack lost outer colors");

        const auto normalized =
            ern::parse_fmg_text("<b>Line 1</b>\r\n<i>Line 2</i><br/>Line 3\t<u>Line 4</u>");
        require(normalized.plain == "Line 1 Line 2 Line 3 Line 4" && normalized.spans.empty(),
                "Whitespace or harmless formatting tags were not normalized cleanly");

        const auto literals = ern::parse_fmg_text("HP < 50% and <custom>tag</custom> + </font>");
        require(literals.plain == "HP < 50% and <custom>tag</custom> + " && literals.spans.empty(),
                "Literal angle brackets or unknown tags were dropped");

        const auto unclosed = ern::parse_fmg_text("<font color=\"#00FF00\">Unclosed");
        require(unclosed.plain == "Unclosed" && unclosed.spans.size() == 1 &&
                    unclosed.spans[0].color == ern::TextColor{0, 255, 0, 255},
                "Unclosed <font> tag did not apply its color to the remainder");

        const auto empty_tag = ern::parse_fmg_text("<font color=\"#00FF00\"></font>Plain");
        require(empty_tag.plain == "Plain" && empty_tag.spans.empty(),
                "An empty colored tag retained unused spans");

        const auto utf8 =
            ern::parse_fmg_text("<font color=\"#66CCFF\">[Wylder] \xE2\x80\x94 +10%</font>");
        require(utf8.plain == "[Wylder] \xE2\x80\x94 +10%" && utf8.spans.size() == 1 &&
                    utf8.spans[0].length == utf8.plain.size(),
                "UTF-8 bytes inside a colored span lost their span length");
    });
}
