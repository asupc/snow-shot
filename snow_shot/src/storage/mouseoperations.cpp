// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/mouseoperations.h"

#include <algorithm>

namespace snow_shot::mouse {
namespace {
constexpr auto Left = Qt::LeftButton;
constexpr auto Right = Qt::RightButton;
constexpr auto Middle = Qt::MiddleButton;
constexpr auto None = Qt::NoButton;
constexpr auto NoMod = Qt::NoModifier;
constexpr auto Alt = Qt::AltModifier;
constexpr auto Control = Qt::ControlModifier;
constexpr auto Shift = Qt::ShiftModifier;
constexpr auto Click = Kind::Click;
constexpr auto DoubleClick = Kind::DoubleClick;
constexpr auto Wheel = Kind::Wheel;
constexpr auto Drag = Kind::Drag;

struct FixedBinding {
    Action action;
    Category category;
    Binding binding;
};

constexpr FixedBinding kActions[] = {
    {Action::ShotCopy, Category::Screenshot, {DoubleClick, Left, NoMod}},
    {Action::ShotSave, Category::Screenshot, {}},
    {Action::ShotQuickSave, Category::Screenshot, {}},
    {Action::ShotPin, Category::Screenshot, {Click, Middle, NoMod}},
    {Action::ShotOcr, Category::Screenshot, {}},
    {Action::ShotOcrCopy, Category::Screenshot, {}},
    {Action::ShotCancel, Category::Screenshot, {}},
    {Action::Back, Category::Screenshot, {Click, Right, NoMod}},
    {Action::Zoom, Category::Pinned, {Wheel, None, NoMod}},
    {Action::FineZoom, Category::Pinned, {Wheel, None, Alt}},
    {Action::Opacity, Category::Pinned, {Wheel, None, Control}},
    {Action::FineOpacity, Category::Pinned, {}},
    {Action::Copy, Category::Pinned, {}},
    {Action::CopyClose, Category::Pinned, {}},
    {Action::CopyText, Category::Pinned, {Click, Right, Shift}},
    {Action::Save, Category::Pinned, {}},
    {Action::ResetZoom, Category::Pinned, {Click, Middle, NoMod}},
    {Action::Thumbnail, Category::Pinned, {}},
    {Action::HideAtTop, Category::Pinned, {}},
    {Action::Recognition, Category::Pinned, {}},
    {Action::Close, Category::Pinned, {DoubleClick, Left, NoMod}},
    {Action::Destroy, Category::Pinned, {}},
    {Action::Menu, Category::Pinned, {Click, Right, NoMod}},
    {Action::Annotation, Category::Pinned, {}},
    {Action::ClickThrough, Category::Pinned, {}},
    {Action::Lock, Category::Pinned, {}},
    {Action::ShowAllWindows, Category::Pinned, {}},
    {Action::HideOtherWindows, Category::Pinned, {}},
    {Action::CloseOtherWindows, Category::Pinned, {}},
    {Action::CloseAllWindows, Category::Pinned, {}},
    {Action::MultiSelect, Category::Pinned, {Click, Left, Control}},
    {Action::Crop, Category::Pinned, {Drag, Right, NoMod}},
    {Action::PanCrop, Category::Pinned, {Drag, Left, Shift}},
    {Action::ApplyCrop, Category::Pinned, {}},
    {Action::CancelCrop, Category::Pinned, {}},
    {Action::Move, Category::Pinned, {Drag, Left, NoMod}},
    {Action::ForceMove, Category::Pinned, {Drag, Left, Alt}},
    {Action::Export, Category::Pinned, {Drag, Left, Control}},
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
        if (action.category == category &&
            get(action.action) == binding)
            return action.action;
    }
    return {};
}
} // namespace snow_shot::mouse
