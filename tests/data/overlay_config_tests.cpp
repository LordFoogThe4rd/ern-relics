#include "data/overlay_config.hpp"
#include "support/check.hpp"

using test::require;

int main() {
    return test::run("overlay INI hotkey and boolean parsing", [] {
        require(ern::parse_hotkey("F1") == 0x70 && ern::parse_hotkey("F8") == 0x77 &&
                    ern::parse_hotkey(" f12 ") == 0x7B && ern::parse_hotkey("F24") == 0x87,
                "Valid function key names did not parse to their virtual-key codes");
        require(!ern::parse_hotkey("") && !ern::parse_hotkey("F0") && !ern::parse_hotkey("F08") &&
                    !ern::parse_hotkey("F25") && !ern::parse_hotkey("0x77") &&
                    !ern::parse_hotkey("119") && !ern::parse_hotkey("Shift+F8"),
                "Invalid or numeric hotkey values were accepted");

        require(ern::parse_ini_bool("true") == true && ern::parse_ini_bool(" TRUE ") == true &&
                    ern::parse_ini_bool("1") == true && ern::parse_ini_bool("yes") == true &&
                    ern::parse_ini_bool("on") == true,
                "Truthy INI booleans were not accepted");
        require(ern::parse_ini_bool("false") == false && ern::parse_ini_bool("False") == false &&
                    ern::parse_ini_bool("0") == false && ern::parse_ini_bool("no") == false &&
                    ern::parse_ini_bool("off") == false,
                "Falsy INI booleans were not accepted");
        require(!ern::parse_ini_bool("") && !ern::parse_ini_bool("maybe") &&
                    !ern::parse_ini_bool("2"),
                "Invalid INI boolean values were accepted");
    });
}
