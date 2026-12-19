#pragma once

#include "relics/preset.hpp"
#include "ui/editor.hpp"
#include "data/preset_types.hpp"
#include <vector>

namespace ern::ui {
struct ImportDialog {
    char code[2048]{};
    char name[33]{};
    std::string last_code;
    std::string paste_error;
    bool focus_code = false;
};

struct PresetBrowser {
    char name[33]{};
    std::string pending_delete;
    std::string pending_replace;
    ImportDialog import_dialog;
    Notice feedback;
    std::string selected;
    ImGuiTextFilter filter;
};

void draw_presets(const EditorView &rt, std::optional<EditorAction> &action, PresetBrowser &browser,
                  const Appearance &appearance, const EquippedRelics *equipped, UiRect editor,
                  bool invalid = false);
} // namespace ern::ui
