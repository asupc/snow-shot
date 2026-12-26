#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTSHORTCUTHINTS_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTSHORTCUTHINTS_H

#include "snow_draw_qt/snow_canvas_types.h"
#include "snow_shot/presentation/screenshotinteractionstate.h"
#include "snow_shot/storage/configurationschema.h"
#include "snow_shot/presentation/shortcutdisplaytext.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QStringList>
#include <QVector>

#include <optional>
#include <utility>

enum class ScreenshotShortcutHintMode {
    Hidden,
    SmartSelection,
    Selection,
    Tool,
    Scrolling,
};

enum class ScreenshotShortcutHintInput {
    Keyboard,
    Mouse,
};

struct ScreenshotShortcutHintRow {
    QString label;
    QString shortcut;
    ScreenshotShortcutHintInput input = ScreenshotShortcutHintInput::Keyboard;
    QStringList shortcutChips;
};

[[nodiscard]] inline bool operator==(const ScreenshotShortcutHintRow& left,
                                     const ScreenshotShortcutHintRow& right) {
    return left.label == right.label && left.shortcut == right.shortcut &&
           left.input == right.input && left.shortcutChips == right.shortcutChips;
}

[[nodiscard]] inline bool operator!=(const ScreenshotShortcutHintRow& left,
                                     const ScreenshotShortcutHintRow& right) {
    return !(left == right);
}

// The hint list is a property of the active canvas workflow, rather than of the
// overlay widget itself. Keeping this context value-type makes the visibility
// matrix easy to exercise without constructing the screenshot UI.
struct ScreenshotShortcutHintContext {
    ScreenshotActiveTool activeTool = ScreenshotActiveTool::Move;
    ScreenshotCaptureMode captureMode = ScreenshotCaptureMode::Inactive;
    QSet<SnowCanvasTool> quickSelectionDisabledTools;
    std::optional<snow_shot::shortcuts::ShortcutBindingMap> configuredShortcuts = std::nullopt;
    bool smartSelectionEnabled = true;
    bool multiRegionEditing = false;
    bool regionOperationActive = false;
    bool regionConstructionActive = false;

    [[nodiscard]] bool operator==(const ScreenshotShortcutHintContext&) const = default;
};

[[nodiscard]] inline bool screenshotShortcutHintAreaIsObscured(const QRectF& hintArea,
                                                               const QRectF& selectionArea,
                                                               const QPointF& cursorPosition) {
    if (!hintArea.isValid() || hintArea.isEmpty()) {
        return false;
    }
    const bool selectionOverlaps =
        selectionArea.isValid() && !selectionArea.isEmpty() && hintArea.intersects(selectionArea);
    return selectionOverlaps || hintArea.contains(cursorPosition);
}

[[nodiscard]] inline ScreenshotShortcutHintMode
screenshotShortcutHintSelectionModeForContext(const ScreenshotShortcutHintContext& context) {
    if (context.captureMode == ScreenshotCaptureMode::IntelligentSelecting) {
        return ScreenshotShortcutHintMode::SmartSelection;
    }
    if (context.captureMode == ScreenshotCaptureMode::ManualSelecting ||
        (context.captureMode == ScreenshotCaptureMode::MovingSelection &&
         context.activeTool == ScreenshotActiveTool::Move)) {
        return ScreenshotShortcutHintMode::Selection;
    }
    return ScreenshotShortcutHintMode::Hidden;
}

[[nodiscard]] inline snow_shot::shortcuts::ShortcutBindingList
screenshotShortcutSchemaDefaultKeys(const QString& actionId) {
    const QJsonValue defaultValue = snow_shot::storage::ConfigurationSchema::defaultValue(
        QStringLiteral("screenshot_shortcuts/") + actionId);
    return snow_shot::shortcuts::shortcutBindingsFromJson(defaultValue, true, 2);
}

[[nodiscard]] inline snow_shot::shortcuts::ShortcutBindingList screenshotConfiguredShortcutHintKeys(
    const std::optional<snow_shot::shortcuts::ShortcutBindingMap>& configuredShortcuts,
    const QString& actionId) {
    if (configuredShortcuts.has_value()) {
        const auto configured = configuredShortcuts->find(actionId);
        if (configured != configuredShortcuts->cend()) {
            return *configured;
        }
    }
    return screenshotShortcutSchemaDefaultKeys(actionId);
}

[[nodiscard]] inline ScreenshotShortcutHintRow screenshotConfiguredShortcutHintRow(
    const std::optional<snow_shot::shortcuts::ShortcutBindingMap>& configuredShortcuts,
    const QString& actionId, const QString& label) {
    return {
        label,
        snow_shot::presentation::formatShortcutListDisplayText(
            screenshotConfiguredShortcutHintKeys(configuredShortcuts, actionId)),
        ScreenshotShortcutHintInput::Keyboard,
        {},
    };
}

inline void appendScreenshotConfiguredShortcutHintRow(
    QVector<ScreenshotShortcutHintRow>& rows,
    const std::optional<snow_shot::shortcuts::ShortcutBindingMap>& configuredShortcuts,
    const QString& actionId, const QString& label) {
    ScreenshotShortcutHintRow row =
        screenshotConfiguredShortcutHintRow(configuredShortcuts, actionId, label);
    if (!row.shortcut.isEmpty()) {
        rows.push_back(std::move(row));
    }
}

inline void appendScreenshotCursorMovementShortcutHintRows(
    QVector<ScreenshotShortcutHintRow>& rows,
    const std::optional<snow_shot::shortcuts::ShortcutBindingMap>& configuredShortcuts) {
    appendScreenshotConfiguredShortcutHintRow(
        rows, configuredShortcuts, QStringLiteral("move_cursor_up"),
        QStringLiteral("向上移动光标"));
    appendScreenshotConfiguredShortcutHintRow(
        rows, configuredShortcuts, QStringLiteral("move_cursor_down"),
        QStringLiteral("向下移动光标"));
    appendScreenshotConfiguredShortcutHintRow(
        rows, configuredShortcuts, QStringLiteral("move_cursor_left"),
        QStringLiteral("向左移动光标"));
    appendScreenshotConfiguredShortcutHintRow(
        rows, configuredShortcuts, QStringLiteral("move_cursor_right"),
        QStringLiteral("向右移动光标"));
}

[[nodiscard]] inline QVector<ScreenshotShortcutHintRow>
screenshotShortcutHintRowsForMode(ScreenshotShortcutHintMode mode,
                                  const ScreenshotShortcutHintContext& context) {
    const auto& configuredShortcuts = context.configuredShortcuts;
    const bool regionInputActive =
        context.regionOperationActive || context.regionConstructionActive;
    if (mode == ScreenshotShortcutHintMode::Hidden || mode == ScreenshotShortcutHintMode::Tool) {
        return {};
    }
    const auto& display = snow_shot::shortcuts::ShortcutDisplayService::instance();
    if (mode == ScreenshotShortcutHintMode::Scrolling) {
        const QString wheel =
            QStringLiteral("鼠标滚轮");
        return {
            {QStringLiteral("垂直滚动"),
             wheel,
             ScreenshotShortcutHintInput::Mouse,
             {}},
            {QStringLiteral("水平滚动"),
             QStringLiteral("%1 + %2")
                 .arg(display.modifierText(Qt::ShiftModifier), wheel),
             ScreenshotShortcutHintInput::Mouse,
             {}},
        };
    }

    QVector<ScreenshotShortcutHintRow> rows;
    appendScreenshotCursorMovementShortcutHintRows(rows, configuredShortcuts);
    if (mode == ScreenshotShortcutHintMode::SmartSelection) {
        rows.push_back(
            {QStringLiteral("切换元素层级"),
             QStringLiteral("鼠标滚轮"),
             ScreenshotShortcutHintInput::Mouse,
             {}});
        if (context.smartSelectionEnabled && !regionInputActive) {
            appendScreenshotConfiguredShortcutHintRow(
                rows, configuredShortcuts,
                QStringLiteral("switch_selection_between_window_and_window_sub_element"),
                QStringLiteral("选择窗口/窗口子元素"));
        }
    } else if (!regionInputActive) {
        appendScreenshotConfiguredShortcutHintRow(
            rows, configuredShortcuts, QStringLiteral("move_entire_selection"),
            QStringLiteral("移动整个选区"));
        if (!context.multiRegionEditing) {
            appendScreenshotConfiguredShortcutHintRow(
                rows, configuredShortcuts,
                QStringLiteral("keep_selection_width_and_height_consistent"),
                QStringLiteral("保持选区宽高一致"));
        }
    }
    if (!context.multiRegionEditing && !regionInputActive) {
        appendScreenshotConfiguredShortcutHintRow(
            rows, configuredShortcuts, QStringLiteral("selection_aspect_ratio_snap"),
            QStringLiteral("选区宽高比吸附"));
    }
    // Region operations block these configured commands in the shortcut controller.
    if (!regionInputActive) {
        appendScreenshotConfiguredShortcutHintRow(
            rows, configuredShortcuts, QStringLiteral("copy_color"),
            QStringLiteral("复制颜色"));
        appendScreenshotConfiguredShortcutHintRow(
            rows, configuredShortcuts, QStringLiteral("toggle_coordinate_mode"),
            QStringLiteral("切换全局/相对坐标"));
        appendScreenshotConfiguredShortcutHintRow(
            rows, configuredShortcuts, QStringLiteral("toggle_cursor_visibility"),
            QStringLiteral("切换鼠标指针显示"));
    }
    rows.push_back(
        {QStringLiteral("切换颜色格式"),
         display.modifierText(Qt::ShiftModifier),
         ScreenshotShortcutHintInput::Keyboard,
         {}});

    if (context.multiRegionEditing && !context.regionConstructionActive &&
        context.activeTool == ScreenshotActiveTool::Move) {
        appendScreenshotConfiguredShortcutHintRow(
            rows, configuredShortcuts, QStringLiteral("duplicate_latest_region"),
            QStringLiteral("复制最近添加的区域"));
    }
    return rows;
}

[[nodiscard]] inline QVector<ScreenshotShortcutHintRow> screenshotShortcutHintRows(
    ScreenshotShortcutHintMode mode,
    const std::optional<snow_shot::shortcuts::ShortcutBindingMap>& configuredShortcuts =
        std::nullopt,
    bool smartSelectionEnabled = true) {
    ScreenshotShortcutHintContext context;
    context.configuredShortcuts = configuredShortcuts;
    context.smartSelectionEnabled = smartSelectionEnabled;
    return screenshotShortcutHintRowsForMode(mode, context);
}

[[nodiscard]] inline bool
screenshotShortcutHintToolIsQuickSelectionDisabled(const ScreenshotShortcutHintContext& context,
                                                   SnowCanvasTool tool) {
    return context.quickSelectionDisabledTools.contains(tool);
}

[[nodiscard]] inline QStringList
screenshotShortcutHintLines(const QVector<ScreenshotShortcutHintRow>& rows) {
    QStringList lines;
    lines.reserve(rows.size());
    for (const ScreenshotShortcutHintRow& row : rows) {
        lines.push_back(QStringLiteral("%1：%2").arg(row.label, row.shortcut));
    }
    return lines;
}

[[nodiscard]] inline QStringList screenshotShortcutHintLines(ScreenshotShortcutHintMode mode) {
    return screenshotShortcutHintLines(screenshotShortcutHintRows(mode));
}

[[nodiscard]] inline QVector<ScreenshotShortcutHintRow>
screenshotShortcutHintRows(const ScreenshotShortcutHintContext& context) {
    if (context.captureMode == ScreenshotCaptureMode::ScrollingCapture) {
        return screenshotShortcutHintRowsForMode(ScreenshotShortcutHintMode::Scrolling, context);
    }

    // Selection-stage hints are independent of the currently selected canvas
    // tool. Keep these stages mapped to the dedicated selection modes so intelligent and
    // manual selection retain their context-specific shortcuts.
    const ScreenshotShortcutHintMode selectionMode =
        screenshotShortcutHintSelectionModeForContext(context);
    if (selectionMode != ScreenshotShortcutHintMode::Hidden) {
        return screenshotShortcutHintRowsForMode(selectionMode, context);
    }

    // Hints are intentionally limited to the canvas editing tools after the
    // selection stages above. Recognition workflows have their own transient
    // UI and should not leave stale drawing instructions over the capture.
    if (context.captureMode != ScreenshotCaptureMode::Editing) {
        return {};
    }

    const auto disabled = [&context](SnowCanvasTool tool) {
        return screenshotShortcutHintToolIsQuickSelectionDisabled(context, tool);
    };
    struct ModifierHint {
        const char* label;
        Qt::KeyboardModifier modifier;
    };
    constexpr ModifierHint maintainAspectRatio{
        "保持宽高比",
        Qt::ShiftModifier};
    constexpr ModifierHint fixedAngleRotation{
        "固定角度旋转",
        Qt::ShiftModifier};
    constexpr ModifierHint bindArrow{
        "绑定箭头", Qt::ShiftModifier};
    constexpr ModifierHint scaleFromCenter{
        "从中心缩放", Qt::AltModifier};
    constexpr ModifierHint drawFromCenter{
        "从中心绘制", Qt::AltModifier};
    constexpr ModifierHint autoAlign{
        "自动对齐", Qt::ControlModifier};
    constexpr ModifierHint drawStraightLine{
        "绘制直线",
        Qt::ShiftModifier};
    constexpr ModifierHint endpointSnapping{
        "端点吸附",
        Qt::ControlModifier};

    QVector<ScreenshotShortcutHintRow> rows;
    const auto append = [&rows](ModifierHint hint, bool enabled = true) {
        if (enabled) {
            rows.push_back(
                {QString::fromUtf8(hint.label),
                 snow_shot::shortcuts::ShortcutDisplayService::instance().modifierText(
                     hint.modifier),
                 ScreenshotShortcutHintInput::Keyboard,
                 {}});
        }
    };
    const auto appendDelete = [&rows](bool enabled = true) {
        if (enabled) {
            rows.push_back(
                {QStringLiteral("删除选中元素"),
                 snow_shot::presentation::formatShortcutDisplayText(
                     snow_shot::shortcuts::bindingFromPortableText(QStringLiteral("Delete"))),
                 ScreenshotShortcutHintInput::Keyboard,
                 {}});
        }
    };

    if (context.activeTool != ScreenshotActiveTool::Eraser &&
        context.activeTool != ScreenshotActiveTool::RectangleEraser &&
        context.activeTool != ScreenshotActiveTool::BrushEraser &&
        context.activeTool != ScreenshotActiveTool::Qr &&
        context.activeTool != ScreenshotActiveTool::Move &&
        context.activeTool != ScreenshotActiveTool::Spotlight &&
        context.activeTool != ScreenshotActiveTool::Watermark &&
        context.activeTool != ScreenshotActiveTool::AutoFilter) {
        appendScreenshotCursorMovementShortcutHintRows(rows, context.configuredShortcuts);
    }
    switch (context.activeTool) {
    case ScreenshotActiveTool::Select:
        append(maintainAspectRatio);
        append(fixedAngleRotation);
        append(scaleFromCenter);
        append(autoAlign);
        appendDelete();
        break;
    case ScreenshotActiveTool::Magnifier:
        append(maintainAspectRatio);
        append(scaleFromCenter);
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::Magnifier));
        break;
    case ScreenshotActiveTool::SpeechBubble:
        append(maintainAspectRatio);
        append(fixedAngleRotation, !disabled(SnowCanvasTool::SpeechBubble));
        append(scaleFromCenter);
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::SpeechBubble));
        break;
    case ScreenshotActiveTool::Shape:
        append(maintainAspectRatio);
        append(fixedAngleRotation, !disabled(SnowCanvasTool::Shape));
        append(scaleFromCenter);
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::Shape));
        break;
    case ScreenshotActiveTool::Arrow:
        append(maintainAspectRatio, !disabled(SnowCanvasTool::Arrow));
        append(fixedAngleRotation);
        append(scaleFromCenter, !disabled(SnowCanvasTool::Arrow));
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::Arrow));
        break;
    case ScreenshotActiveTool::Distance:
        append(maintainAspectRatio, !disabled(SnowCanvasTool::Distance));
        append(fixedAngleRotation);
        append(scaleFromCenter, !disabled(SnowCanvasTool::Distance));
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::Distance));
        break;
    case ScreenshotActiveTool::Angle:
        append(maintainAspectRatio, !disabled(SnowCanvasTool::Angle));
        append(fixedAngleRotation);
        append(scaleFromCenter, !disabled(SnowCanvasTool::Angle));
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::Angle));
        break;
    case ScreenshotActiveTool::Bracket:
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::Bracket));
        break;
    case ScreenshotActiveTool::Line:
        append(maintainAspectRatio, !disabled(SnowCanvasTool::Line));
        append(fixedAngleRotation);
        append(scaleFromCenter, !disabled(SnowCanvasTool::Line));
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::Line));
        break;
    case ScreenshotActiveTool::Brush:
        append(drawStraightLine);
        append(endpointSnapping);
        append(maintainAspectRatio, !disabled(SnowCanvasTool::FreeDraw));
        append(fixedAngleRotation, !disabled(SnowCanvasTool::FreeDraw));
        append(scaleFromCenter, !disabled(SnowCanvasTool::FreeDraw));
        append(autoAlign, !disabled(SnowCanvasTool::FreeDraw));
        appendDelete(!disabled(SnowCanvasTool::FreeDraw));
        break;
    case ScreenshotActiveTool::RectangleHighlight:
        append(maintainAspectRatio);
        append(fixedAngleRotation, !disabled(SnowCanvasTool::RectangleHighlight));
        append(scaleFromCenter);
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::RectangleHighlight));
        break;
    case ScreenshotActiveTool::BrushHighlight:
        appendDelete(!disabled(SnowCanvasTool::PenHighlight));
        break;
    case ScreenshotActiveTool::Text:
        append(fixedAngleRotation, !disabled(SnowCanvasTool::Text));
        append(scaleFromCenter, !disabled(SnowCanvasTool::Text));
        append(autoAlign, !disabled(SnowCanvasTool::Text));
        appendDelete(!disabled(SnowCanvasTool::Text));
        break;
    case ScreenshotActiveTool::SequenceNumber:
        append(bindArrow);
        append(fixedAngleRotation, !disabled(SnowCanvasTool::SerialNumber));
        append(scaleFromCenter, !disabled(SnowCanvasTool::SerialNumber));
        append(autoAlign, !disabled(SnowCanvasTool::SerialNumber));
        appendDelete(!disabled(SnowCanvasTool::SerialNumber));
        break;
    case ScreenshotActiveTool::BrushFilter:
        append(drawStraightLine);
        append(maintainAspectRatio, !disabled(SnowCanvasTool::PenFilter));
        append(fixedAngleRotation, !disabled(SnowCanvasTool::PenFilter));
        append(scaleFromCenter, !disabled(SnowCanvasTool::PenFilter));
        append(autoAlign, !disabled(SnowCanvasTool::PenFilter));
        appendDelete(!disabled(SnowCanvasTool::PenFilter));
        break;
    case ScreenshotActiveTool::SmartEraser:
    case ScreenshotActiveTool::RectangleFilter:
        append(maintainAspectRatio);
        append(fixedAngleRotation, !disabled(SnowCanvasTool::RectangleFilter));
        append(scaleFromCenter);
        append(autoAlign);
        appendDelete(!disabled(SnowCanvasTool::RectangleFilter));
        break;
    case ScreenshotActiveTool::Move:
        appendScreenshotConfiguredShortcutHintRow(
            rows, context.configuredShortcuts, QStringLiteral("toggle_cursor_visibility"),
            QStringLiteral("切换鼠标指针显示"));
        break;
    case ScreenshotActiveTool::RectangleEraser:
        append(maintainAspectRatio);
        append(drawFromCenter);
        break;
    case ScreenshotActiveTool::BrushEraser:
        append(drawStraightLine);
        break;
    case ScreenshotActiveTool::Eraser:
    case ScreenshotActiveTool::Qr:
    case ScreenshotActiveTool::Spotlight:
    case ScreenshotActiveTool::Watermark:
    case ScreenshotActiveTool::AutoFilter:
        break;
    }
    return rows;
}

[[nodiscard]] inline QStringList
screenshotShortcutHintLines(const ScreenshotShortcutHintContext& context) {
    return screenshotShortcutHintLines(screenshotShortcutHintRows(context));
}

[[nodiscard]] inline ScreenshotShortcutHintMode
screenshotShortcutHintModeForContext(const ScreenshotShortcutHintContext& context) {
    if (context.captureMode == ScreenshotCaptureMode::ScrollingCapture) {
        return ScreenshotShortcutHintMode::Scrolling;
    }

    const ScreenshotShortcutHintMode selectionMode =
        screenshotShortcutHintSelectionModeForContext(context);
    if (selectionMode != ScreenshotShortcutHintMode::Hidden) {
        return selectionMode;
    }

    return screenshotShortcutHintRows(context).isEmpty() ? ScreenshotShortcutHintMode::Hidden
                                                         : ScreenshotShortcutHintMode::Tool;
}

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTSHORTCUTHINTS_H
