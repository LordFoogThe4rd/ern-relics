#include "ui/presets.hpp"
#include "app/editor_view.hpp"
#include "relics/preset_code.hpp"
#include "ui/diagnostics.hpp"
#include "ui/edit_feedback.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace ern::ui {
namespace {
float preset_slot_height(const Appearance &appearance) {
    const float art = appearance.space(9);
    const float curse_height = std::max(appearance.space(4), ImGui::GetFontSize());
    // Sum rounded parts so fractional display scaling cannot add an inner scrollbar.
    return appearance.space(2) * 2 + art + appearance.space(4) +
           effects_per_relic * (appearance.space(5) + curse_height) +
           (effects_per_relic - 1) * appearance.space(2);
}

auto find_existing_preset(const std::vector<SavedPreset> &presets, std::string_view name) {
    return std::find_if(presets.begin(), presets.end(), [&](const auto &saved) {
        return std::equal(saved.name.begin(), saved.name.end(), name.begin(), name.end(),
                          [](char left, char right) {
                              const auto lower = [](char ch) {
                                  return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
                              };
                              return lower(left) == lower(right);
                          });
    });
}

void preset_slot(const EditorView &rt, const Appearance &appearance, std::size_t index,
                 const Preset &preset, const PresetStage *staged, const EquippedRelics *equipped) {
    const auto *relic = equipped && equipped->slots[index] ? &*equipped->slots[index] : nullptr;
    const auto *info = relic ? rt.items().find(relic->item_id) : nullptr;
    const bool ready = staged && staged->drafts.slots[index] && rt.editing_supported();
    const bool deep = index >= effects_per_relic;
    const float art = appearance.space(9);
    const float height = preset_slot_height(appearance);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {appearance.space(2), appearance.space(2)});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, rgb(9, 15, 26, .5f));
    ImGui::BeginChild("preset-slot", {0, height}, ImGuiChildFlags_Borders);
    ImGui::PushFont(appearance.relic_font);
    const auto position = ImGui::GetCursorScreenPos();
    if (preset.slots[index] && relic)
        appearance.portrait(rt.presentation(), info, position, art, !ready);
    else
        appearance.empty_portrait(rt.presentation(), deep, position, art);
    const auto label = std::string(deep ? "Deep slot " : "Normal slot ") +
                       std::to_string(index % effects_per_relic + 1);
    const char *status = ready ? "Ready" : preset.slots[index] ? "Skipped" : "Omitted";
    const auto size = appearance.badge_size(status);
    const float right = position.x + ImGui::GetContentRegionAvail().x;
    const bool tag_hovered =
        appearance.trailing_badge(status, {position.x, position.y, right - position.x, size.y},
                                  ready                 ? ice
                                  : preset.slots[index] ? amber
                                                        : muted,
                                  0);
    const auto name = rt.presentation().name(info);
    const float header_width =
        std::max(0.f, right - size.x - position.x - art - appearance.space(4));
    const auto title = elide_text(name.c_str(), header_width);
    const auto caption = elide_text(label.c_str(), header_width);
    const auto caption_ink = text_ink(caption.c_str()), title_ink = text_ink(title.c_str());
    const float gap = appearance.space(1);
    const float caption_height = caption_ink.y - caption_ink.x;
    const float top =
        position.y + std::round((art - caption_height - gap - title_ink.y + title_ink.x) / 2);
    auto *draw = ImGui::GetWindowDrawList();
    const ImVec2 text_start{position.x + art + appearance.space(2), position.y};
    draw->PushClipRect(text_start, {text_start.x + header_width, position.y + art}, true);
    draw->AddText({position.x + art + appearance.space(2), top - caption_ink.x},
                  ImGui::GetColorU32(muted), caption.c_str());
    draw->AddText(
        {position.x + art + appearance.space(2), top + caption_height + gap - title_ink.x},
        ImGui::GetColorU32(ivory), title.c_str());
    draw->PopClipRect();
    ImGui::Dummy({ImGui::GetContentRegionAvail().x, art});
    if (tag_hovered) {
        const auto reason = ready ? std::string("This template fits the equipped relic.")
                            : !preset.slots[index]
                                ? std::string("This slot was omitted from the preset.")
                            : staged && !staged->skipped[index].empty()
                                ? staged->skipped[index]
                                : "No editable relic is equipped in this slot.";
        ImGui::SetTooltip("%s", reason.c_str());
    }
    ImGui::SetCursorScreenPos({position.x, position.y + art + appearance.space(2)});
    ImGui::Separator();
    const ImVec2 effects_position{position.x, position.y + art + appearance.space(4)};
    if (preset.slots[index]) {
        const auto &effects = *preset.slots[index];
        bool first = true;
        for (std::size_t effect = 0; effect < effects_per_relic; ++effect) {
            if (effects.rows[effect].effect == UINT32_MAX)
                continue;
            if (first)
                ImGui::SetCursorScreenPos(effects_position);
            else
                vertical_gap(appearance.space(2));
            first = false;
            appearance.effect_pair(rt.presentation(), effects.rows[effect].effect,
                                   effects.rows[effect].curse, deep, false);
        }
    } else {
        ImGui::SetCursorScreenPos(effects_position);
        ImGui::TextColored(muted, "Slot omitted");
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}
void delete_dialog(std::optional<EditorAction> &action, PresetBrowser &browser,
                   const Appearance &appearance, UiRect editor, bool stopped) {
    const float width = std::min(appearance.space(105), editor.width - appearance.space(10));
    ImGui::SetNextWindowPos({editor.x + editor.width / 2, editor.y + editor.height / 2},
                            ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSizeConstraints({width, 0}, {width, editor.height - appearance.space(10)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                        {std::round(appearance.space(4)), std::round(appearance.space(4))});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, appearance.space(1));
    bool open = !stopped;
    if (stopped)
        browser.pending_delete.clear();
    if (ImGui::BeginPopupModal("Delete preset?", &open,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
        heading("Delete preset?", appearance.name_font);
        ImGui::Dummy({0, appearance.space(1)});
        ImGui::TextWrapped("%s", browser.pending_delete.c_str());
        notice({"This cannot be undone."});
        ImGui::Dummy({0, appearance.space(2)});
        const float button_width = (ImGui::GetContentRegionAvail().x - appearance.space(2)) / 2;
        if (button("Cancel", {button_width, appearance.space(9)}) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            browser.pending_delete.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine(0, appearance.space(2));
        if (danger_button("Delete preset", {button_width, appearance.space(9)})) {
            action = DeletePreset{browser.pending_delete};
            browser.pending_delete.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

void replace_dialog(std::optional<EditorAction> &action, PresetBrowser &browser,
                    const Appearance &appearance, UiRect editor, bool can_save, bool stopped,
                    bool invalid) {
    const float width = std::min(appearance.space(105), editor.width - appearance.space(10));
    ImGui::SetNextWindowPos({editor.x + editor.width / 2, editor.y + editor.height / 2},
                            ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSizeConstraints({width, 0}, {width, editor.height - appearance.space(10)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                        {std::round(appearance.space(4)), std::round(appearance.space(4))});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, appearance.space(1));
    bool open = !stopped;
    if (stopped)
        browser.pending_replace.clear();
    if (ImGui::BeginPopupModal("Replace preset?", &open,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
        heading("Replace preset?", appearance.name_font);
        ImGui::Dummy({0, appearance.space(1)});
        ImGui::TextWrapped("%s", browser.pending_replace.c_str());
        notice(
            {"Replace its saved effects with the currently equipped effects. This cannot be undone."});
        ImGui::Dummy({0, appearance.space(2)});
        const float button_width = (ImGui::GetContentRegionAvail().x - appearance.space(2)) / 2;
        if (button("Cancel", {button_width, appearance.space(9)}) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            browser.pending_replace.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine(0, appearance.space(2));
        ImGui::BeginDisabled(!can_save);
        if (danger_button("Replace preset", {button_width, appearance.space(9)})) {
            action = SavePreset{browser.pending_replace, PresetSaveMode::Replace, invalid};
            browser.pending_replace.clear();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

void preset_slot_grid(const EditorView &rt, const Appearance &appearance, const Preset &preset,
                      const PresetStage *staged, const EquippedRelics *equipped) {
    const int columns = ImGui::GetContentRegionAvail().x >= appearance.space(195) ? 3 : 2;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {appearance.space(1), appearance.space(1)});
    if (ImGui::BeginTable("preset-slots", columns,
                          ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings |
                              ImGuiTableFlags_NoPadOuterX)) {
        for (std::size_t i = 0; i < preset.slots.size(); ++i) {
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(i));
            preset_slot(rt, appearance, i, preset, staged, equipped);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
}

void import_preset_dialog(const EditorView &rt, std::optional<EditorAction> &action,
                          PresetBrowser &browser, const Appearance &appearance,
                          const EquippedRelics *equipped, UiRect editor, bool stopped) {
    const auto &style = ImGui::GetStyle();
    const float width = std::min(appearance.space(220), editor.width - appearance.space(8));
    const float max_height = editor.height - appearance.space(8);
    ImGui::SetNextWindowPos({editor.x + editor.width / 2, editor.y + editor.height / 2},
                            ImGuiCond_Always, {.5f, .5f});
    ImGui::SetNextWindowSizeConstraints({width, 0}, {width, max_height});
    const float padding = std::round(appearance.space(4));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {padding, padding});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, appearance.space(1));
    bool open = !stopped;
    auto &dialog = browser.import_dialog;
    if (stopped)
        dialog = {};
    if (ImGui::BeginPopupModal("Import preset", &open,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize)) {
        heading("Import preset", appearance.name_font);
        ImGui::Dummy({0, appearance.space(2)});
        const float paste_width = std::max(appearance.space(18), ImGui::CalcTextSize("Paste").x +
                                                                     style.FramePadding.x * 2);
        ImGui::SetNextItemWidth(
            std::max(appearance.space(10),
                     ImGui::GetContentRegionAvail().x - paste_width - style.ItemSpacing.x));
        if (dialog.focus_code) {
            ImGui::SetKeyboardFocusHere();
            dialog.focus_code = false;
        }
        if (ImGui::InputTextWithHint("##import-code", "ERN1-... or preset JSON", dialog.code,
                                     sizeof(dialog.code)))
            dialog.paste_error.clear();
        ImGui::SameLine();
        if (button("Paste", {paste_width, 0})) {
            const char *clipboard = ImGui::GetClipboardText();
            if (!clipboard || clipboard[0] == '\0')
                dialog.paste_error = "Clipboard does not contain text.";
            else {
                const std::size_t length = std::strlen(clipboard);
                if (length >= sizeof(dialog.code))
                    dialog.paste_error = "Clipboard text is too long to be a preset code.";
                else {
                    std::memcpy(dialog.code, clipboard, length + 1);
                    dialog.paste_error.clear();
                }
            }
        }
        const std::string_view code_text = dialog.code;
        const auto decoded = decode_preset_code(code_text);
        const auto *parsed =
            dialog.paste_error.empty() ? std::get_if<PresetCode>(&decoded) : nullptr;
        const auto *decode_error = std::get_if<PresetCodeError>(&decoded);
        if (code_text != dialog.last_code) {
            dialog.last_code.assign(code_text);
            if (parsed && !parsed->name.empty()) {
                const std::size_t copy_len = std::min(parsed->name.size(), sizeof(dialog.name) - 1);
                std::memcpy(dialog.name, parsed->name.data(), copy_len);
                dialog.name[copy_len] = '\0';
            }
        }
        std::optional<PresetStage> staged;
        std::size_t ready_count = 0;
        std::size_t template_count = 0;
        if (parsed) {
            template_count = static_cast<std::size_t>(
                std::count_if(parsed->preset.slots.begin(), parsed->preset.slots.end(),
                              [](const auto &slot) { return slot.has_value(); }));
            if (equipped) {
                staged = stage_preset(parsed->preset, *equipped, rt.validator(), rt.context);
                ready_count = static_cast<std::size_t>(
                    std::count_if(staged->drafts.slots.begin(), staged->drafts.slots.end(),
                                  [](const auto &slot) { return slot.has_value(); }));
            }
        }
        const std::string_view import_name = dialog.name;
        const auto existing = find_existing_preset(*rt.presets, import_name);
        const bool replacing = existing != rt.presets->end();
        const bool name_valid = valid_preset_name(import_name);
        std::string name_warning;
        if (parsed) {
            if (!import_name.empty() && !name_valid)
                name_warning = preset_store_message(PresetStoreError::InvalidName);
            else if (replacing)
                name_warning = "A preset named \"" + existing->name +
                               "\" already exists. Replacing will overwrite it.";
        }
        if (!dialog.paste_error.empty())
            notice({dialog.paste_error, amber});
        else if (decode_error)
            notice({preset_code_message(*decode_error),
                    *decode_error == PresetCodeError::Empty ? muted : amber});
        else if (parsed) {
            ImGui::TextColored(muted, "%zu %s, %zu %s ready to load", template_count,
                               template_count == 1 ? "relic template" : "relic templates",
                               ready_count, ready_count == 1 ? "slot" : "slots");
            const float avail_width = ImGui::GetContentRegionAvail().x;
            const int columns = avail_width >= appearance.space(195) ? 3 : 2;
            const int rows = (static_cast<int>(relic_slot_count) + columns - 1) / columns;
            const float card_height = preset_slot_height(appearance);
            const float natural_height = rows * (card_height + appearance.space(2));
            const float warning_height =
                name_warning.empty()
                    ? 0.f
                    : ImGui::CalcTextSize(name_warning.c_str(), nullptr, false, avail_width).y +
                          style.ItemSpacing.y;
            const float below_height = appearance.space(2) + style.ItemSpacing.y +
                                       ImGui::GetFrameHeight() + style.ItemSpacing.y +
                                       warning_height + appearance.space(2) + style.ItemSpacing.y +
                                       appearance.space(9) + padding + appearance.space(2);
            const float available_for_grid = max_height - ImGui::GetCursorPosY() - below_height;
            const float preview_height = std::min(
                natural_height, std::max(card_height + appearance.space(2), available_for_grid));
            ImGui::BeginChild("import-slot-previews", {0, preview_height});
            preset_slot_grid(rt, appearance, parsed->preset, staged ? &*staged : nullptr, equipped);
            ImGui::EndChild();
            ImGui::Dummy({0, appearance.space(2)});
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(muted, "Save as");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
            ImGui::InputTextWithHint("##import-name", "Preset name", dialog.name,
                                     sizeof(dialog.name));
            if (!name_warning.empty())
                notice({name_warning, amber});
        }
        ImGui::Dummy({0, appearance.space(2)});
        const float cancel_width = appearance.space(22);
        const float save_width =
            std::max(appearance.space(34),
                     ImGui::CalcTextSize("Replace preset").x + style.FramePadding.x * 2);
        const float load_width =
            std::max(appearance.space(34),
                     ImGui::CalcTextSize("Load into drafts").x + style.FramePadding.x * 2);
        if (button("Cancel", {cancel_width, appearance.space(9)}) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            dialog = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        const float right_buttons = save_width + load_width + style.ItemSpacing.x;
        const float right_start = ImGui::GetWindowContentRegionMax().x - right_buttons;
        if (right_start > ImGui::GetCursorPosX())
            ImGui::SetCursorPosX(right_start);
        ImGui::BeginDisabled(stopped || !parsed || !name_valid);
        const bool save_clicked =
            replacing ? danger_button("Replace preset", {save_width, appearance.space(9)})
                      : button("Save preset", {save_width, appearance.space(9)});
        if (save_clicked && parsed) {
            action =
                ImportPreset{replacing ? existing->name : std::string(import_name), parsed->preset,
                             replacing ? PresetSaveMode::Replace : PresetSaveMode::Create};
            dialog = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(stopped || !parsed || !rt.editing_supported() || !ready_count);
        if (primary_button("Load into drafts", {load_width, appearance.space(9)}) && parsed) {
            action = LoadPreset{parsed->preset};
            dialog = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

} // namespace

void draw_presets(const EditorView &rt, std::optional<EditorAction> &action, PresetBrowser &browser,
                  const Appearance &appearance, const EquippedRelics *equipped, UiRect editor,
                  bool invalid) {
    const auto &style = ImGui::GetStyle();
    const bool stopped = rt.worker_stopped();
    const float footer_y =
        ImGui::GetCursorPosY() + ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeight();
    ImGui::BeginChild("preset-browser",
                      {0, std::max(1.f, footer_y - ImGui::GetCursorPosY() - appearance.space(2) -
                                            notification_space(appearance))});
    if (!rt.presets->empty()) {
        const float list_width =
            std::min(appearance.space(40), ImGui::GetContentRegionAvail().x * .27f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        ImGui::BeginChild("saved-presets", {list_width, 0}, ImGuiChildFlags_Borders);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                            {appearance.space(2), appearance.space(2)});
        ImGui::BeginChild("preset-search", {0, 0},
                          ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (ImGui::InputTextWithHint("##search", "Search presets...", browser.filter.InputBuf,
                                     sizeof(browser.filter.InputBuf)))
            browser.filter.Build();
        ImGui::TextColored(muted, "Saved presets");
        ImGui::EndChild();
        ImGui::PopStyleVar();
        vertical_gap(0);
        ImGui::BeginChild("saved-preset-list", {0, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        bool visible = false;
        for (const auto &entry : (*rt.presets)) {
            if (!browser.filter.PassFilter(entry.name.c_str()))
                continue;
            visible = true;
            ImGui::PushID(entry.name.c_str());
            const auto position = ImGui::GetCursorScreenPos();
            const auto width = ImGui::GetContentRegionAvail().x;
            const bool active = browser.selected == entry.name;
            const auto count =
                entry.contents
                    ? std::count_if(entry.contents->slots.begin(), entry.contents->slots.end(),
                                    [](const auto &slot) { return slot.has_value(); })
                    : 0;
            const auto subtitle =
                entry.contents
                    ? std::to_string(count) + (count == 1 ? " relic template" : " relic templates")
                    : "Cannot read preset";
            const auto name = elide_text(
                entry.name.c_str(), std::max(appearance.space(5), width - appearance.space(5)));
            const auto name_ink = text_ink(name.c_str());
            const auto subtitle_ink = text_ink(subtitle.c_str());
            const float content_height =
                name_ink.y - name_ink.x + appearance.space(1) + subtitle_ink.y - subtitle_ink.x;
            const float height =
                std::ceil(std::max(appearance.space(10), content_height + appearance.space(4)));
            if (sidebar_item("##preset", active, {width, height})) {
                browser.selected = entry.name;
                browser.feedback = {};
            }
            if (name != entry.name && ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", entry.name.c_str());
            auto *draw = ImGui::GetWindowDrawList();
            draw->PushClipRect({position.x + appearance.space(1), position.y},
                               {position.x + width - appearance.space(1), position.y + height},
                               true);
            const float top = std::round(position.y + (height - content_height) / 2);
            draw->AddText({position.x + appearance.space(2), top - name_ink.x},
                          ImGui::GetColorU32(ivory), name.c_str());
            draw->AddText({position.x + appearance.space(2),
                           top + name_ink.y - name_ink.x + appearance.space(1) - subtitle_ink.x},
                          ImGui::GetColorU32(entry.contents ? muted : amber), subtitle.c_str());
            draw->PopClipRect();
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        if (!visible) {
            const auto at = ImGui::GetCursorScreenPos(), available = ImGui::GetContentRegionAvail();
            centered_text("No matching presets", {at.x, at.y, available.x, available.y}, nullptr, 0,
                          muted);
        }
        ImGui::EndChild();
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::SameLine(0, appearance.space(2));
    }
    ImGui::BeginChild("preset-preview", {0, 0}, ImGuiChildFlags_Borders);
    const auto entry = std::find_if(rt.presets->begin(), rt.presets->end(), [&](const auto &value) {
        return value.name == browser.selected;
    });
    if (entry != rt.presets->end()) {
        const auto preset = entry->contents;
        std::optional<PresetStage> staged;
        if (preset && equipped)
            staged = stage_preset(*preset, *equipped, rt.validator(), rt.context, invalid);
        const auto count =
            staged ? std::count_if(staged->drafts.slots.begin(), staged->drafts.slots.end(),
                                   [](const auto &value) { return value.has_value(); })
                   : 0;
        const auto share_code = preset ? encode_preset_code(*preset, entry->name) : std::nullopt;
        const float delete_width = appearance.space(26);
        const float copy_width = appearance.space(22);
        const float load_width = appearance.space(33);
        const float buttons_width =
            delete_width + copy_width + load_width + style.ItemSpacing.x * 2;
        const auto title = elide_text(
            entry->name.c_str(),
            std::max(appearance.space(10), ImGui::GetContentRegionAvail().x - buttons_width));
        heading(title.c_str(), appearance.name_font, ImGui::GetFrameHeight());
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - buttons_width);
        ImGui::BeginDisabled(stopped);
        if (button("Delete preset", {delete_width, 0})) {
            browser.pending_delete = entry->name;
            ImGui::OpenPopup("Delete preset?");
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(stopped || !share_code);
        if (button("Copy code", {copy_width, 0}) && share_code) {
            ImGui::SetClipboardText(share_code->c_str());
            browser.feedback =
                feedback("Preset code copied",
                         "Copied share code for \"" + entry->name + "\" to the clipboard.",
                         NoticeKind::Success);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!rt.editing_supported() || !count);
        if (primary_button("Load into drafts", {load_width, 0}))
            action = LoadPreset{*preset, invalid};
        ImGui::EndDisabled();
        ImGui::TextColored(muted, "%zu slots ready to load", static_cast<std::size_t>(count));
        ImGui::BeginChild("preset-slot-previews", {0, 0});
        if (preset)
            preset_slot_grid(rt, appearance, *preset, staged ? &*staged : nullptr, equipped);
        else
            notice({"This file is not a valid relic preset.", amber});
        ImGui::EndChild();
    } else if (rt.preset_error)
        empty_state(appearance, "Presets unavailable",
                    "Check folder permissions and reopen Presets to retry.");
    else
        empty_state(appearance, "Save your equipped relics",
                    "Give this setup a name below or import a preset code to get started.");
    delete_dialog(action, browser, appearance, editor, stopped);
    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::SetCursorPosY(footer_y);
    const auto footer = ImGui::GetCursorScreenPos();
    const float footer_width = ImGui::GetContentRegionAvail().x;
    if (stopped) {
        draw_diagnostics(rt, action, appearance, equipped, std::nullopt, editor);
        ImGui::SameLine();
    }
    ImGui::BeginDisabled(stopped);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(muted, "Save equipped effects");
    ImGui::SameLine();
    const float save_width = std::max(
        appearance.space(34), ImGui::CalcTextSize("Replace preset").x + style.FramePadding.x * 2);
    const float import_width = std::max(appearance.space(26), ImGui::CalcTextSize("Import code").x +
                                                                  style.FramePadding.x * 2);
    ImGui::SetNextItemWidth(std::max(appearance.space(10), ImGui::GetContentRegionAvail().x -
                                                               save_width - import_width -
                                                               style.ItemSpacing.x * 2));
    ImGui::InputTextWithHint("##preset-name", "Preset name", browser.name, sizeof(browser.name));
    ImGui::SameLine();
    const std::string_view name = browser.name;
    const auto existing = find_existing_preset(*rt.presets, name);
    const bool replacing = existing != rt.presets->end();
    const bool can_save = equipped && rt.editing_supported();
    ImGui::BeginDisabled(!can_save || name.empty());
    if (button(replacing ? "Replace preset" : "Save preset", {save_width, 0})) {
        if (replacing) {
            browser.pending_replace = existing->name;
            ImGui::OpenPopup("Replace preset?");
        } else
            action = SavePreset{browser.name, PresetSaveMode::Create, invalid};
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (button("Import code", {import_width, 0})) {
        browser.import_dialog = {};
        browser.import_dialog.focus_code = true;
        ImGui::OpenPopup("Import preset");
    }
    ImGui::EndDisabled();
    replace_dialog(action, browser, appearance, editor, can_save, stopped, invalid);
    import_preset_dialog(rt, action, browser, appearance, equipped, editor, stopped);
    if (const auto *reason = rt.editing_lock_reason()) {
        auto locked = read_only_notice(reason);
        notification(locked, appearance, {footer.x, footer.y, footer_width, 0});
    } else
        notification(browser.feedback, appearance, {footer.x, footer.y, footer_width, 0});
}
} // namespace ern::ui
