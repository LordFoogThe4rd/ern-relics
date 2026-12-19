#include "app/editor_session.hpp"

namespace ern {
void EditorSession::sync(const EquippedRelics &equipped) {
    for (std::size_t i = 0; i < drafts_.size(); ++i) {
        // Keep every changed draft, including one whose equipped slot became empty.
        if (drafts_[i] && drafts_[i]->effects != drafts_[i]->original.effects)
            continue;
        reload(i, equipped);
    }
}

void EditorSession::reload(std::size_t slot, const EquippedRelics &equipped) {
    drafts_[slot] =
        equipped.slots[slot]
            ? std::optional<Draft>{Draft{*equipped.slots[slot], equipped.slots[slot]->effects}}
            : std::nullopt;
}

void EditorSession::set_effect(std::size_t slot, EffectPosition effect, std::uint32_t id) {
    effect_at(drafts_[slot]->effects, effect) = id;
}

void EditorSession::set_effects(std::size_t slot, Effects effects) {
    drafts_[slot]->effects = effects;
}

void EditorSession::discard() {
    for (auto &draft : drafts_)
        if (draft)
            draft->effects = draft->original.effects;
}

DraftReview EditorSession::review(const EquippedRelics *equipped, const RelicValidator &rules,
                                  const RuleContext &context, bool invalid) const {
    return review_drafts(drafts_, equipped, rules, context, invalid);
}

DraftApplyResult EditorSession::apply(const EquippedRelics *equipped, const RelicValidator &rules,
                                      const RuleContext &context, const DraftWriter &write,
                                      bool invalid) {
    return apply_drafts(drafts_, review(equipped, rules, context, invalid), write);
}

PresetStage EditorSession::load_preset(const Preset &preset, const EquippedRelics &equipped,
                                       const RelicValidator &rules, const RuleContext &context,
                                       bool invalid) {
    auto staged = stage_preset(preset, equipped, rules, context, invalid);
    for (std::size_t i = 0; i < drafts_.size(); ++i)
        if (staged.drafts.slots[i])
            drafts_[i] = Draft{*equipped.slots[i], *staged.drafts.slots[i]};
    return staged;
}
} // namespace ern
