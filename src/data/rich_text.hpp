#pragma once

#include "data/asset_types.hpp"
#include <string_view>

namespace ern {
RichText parse_fmg_text(std::string_view raw);
} // namespace ern
