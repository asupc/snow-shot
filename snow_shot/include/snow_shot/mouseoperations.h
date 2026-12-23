// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <optional>
#include <Qt>

namespace snow_shot::mouse {
enum class Category { Screenshot, Pinned };
enum class Kind { None, Click, DoubleClick, Wheel, Drag };
enum class Action {
    ShotCopy,
    ShotSave,
    ShotQuickSave,
    ShotPin,
    ShotOcr,
    ShotOcrCopy,
    ShotCancel,
    Back,
    Zoom,
    FineZoom,
    Opacity,
    FineOpacity,
    Copy,
    CopyClose,
    CopyText,
    Save,
    ResetZoom,
    Thumbnail,
    HideAtTop,
    Recognition,
    Close,
    Destroy,
    Menu,
    Annotation,
    ClickThrough,
    Lock,
    ShowAllWindows,
    HideOtherWindows,
    CloseOtherWindows,
    CloseAllWindows,
    MultiSelect,
    Crop,
    PanCrop,
    ApplyCrop,
    CancelCrop,
    Move,
    ForceMove,
    Export,
    Count
};
struct Binding {
    Kind kind = Kind::None;
    Qt::MouseButton button = Qt::NoButton;
    Qt::KeyboardModifiers modifiers{};
    friend bool operator==(const Binding&, const Binding&) = default;
};

[[nodiscard]] Qt::KeyboardModifiers modifiers(Qt::KeyboardModifiers keys);

// Screenshot and pinned-window mouse handling is intentionally fixed. The
// configurable global/mouse gesture pages were removed from the basic product.
class Bindings {
  public:
    Bindings();
    [[nodiscard]] Binding get(Action action) const;
    [[nodiscard]] std::optional<Action> match(Category category, Binding binding) const;

  private:
    std::array<Binding, static_cast<size_t>(Action::Count)> m_items{};
};

} // namespace snow_shot::mouse
