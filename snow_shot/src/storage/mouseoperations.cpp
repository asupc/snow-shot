// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/mouseoperations.h"

#include <algorithm>

namespace snow_shot::mouse {
namespace {
constexpr auto Left = Qt::LeftButton;
constexpr auto Right = Qt::RightButton;
constexpr auto NoMod = Qt::NoModifier;
constexpr auto Click = Kind::Click;
constexpr auto DoubleClick = Kind::DoubleClick;

struct FixedBinding {
    Action action;
    Category category;
    Binding binding;
};

constexpr FixedBinding kActions[] = {
    {Action::ShotCopy, Category::Screenshot, {DoubleClick, Left, NoMod}},
    {Action::ShotSave, Category::Screenshot, {}},
    {Action::ShotQuickSave, Category::Screenshot, {}},
    {Action::ShotCancel, Category::Screenshot, {}},
    {Action::Back, Category::Screenshot, {Click, Right, NoMod}},
};
static_assert(std::size(kActions) == static_cast<size_t>(Action::Count));
} // namespace

Qt::KeyboardModifiers modifiers(Qt::KeyboardModifiers keys) {
    return keys & (Qt::MetaModifier | Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
}

Bindings::Bindings() {
    for (const auto& action : kActions)
        m_items[static_cast<size_t>(action.action)] = action.binding;
}

Binding Bindings::get(Action action) const {
    return m_items[static_cast<size_t>(action)];
}

std::optional<Action> Bindings::match(Category category, Binding binding) const {
    if (binding.kind == Kind::None)
        return {};
    for (const auto& action : kActions) {
        if (action.category == category && get(action.action) == binding)
            return action.action;
    }
    return {};
}
} // namespace snow_shot::mouse
