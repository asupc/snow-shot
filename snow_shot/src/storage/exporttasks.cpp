// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/storage/exporttasks.h"

#include <QCoreApplication>

namespace snow_shot::storage {
namespace {
using Type = ScreenshotType;
constexpr ExportTaskOption options[] = {
    {ExportTask::CopyImage, Type::All, u"copy_to_clipboard",
     "复制到剪贴板"},
    {ExportTask::CopyImage, Type::Normal, u"copy_to_clipboard.normal",
     "复制到剪贴板（普通截图）"},
    {ExportTask::CopyImage, Type::Scrolling, u"copy_to_clipboard.scrolling",
     "复制到剪贴板（滚动截图）"},
    {ExportTask::CopyFile, Type::All, u"copy_file",
     "复制文件"},
    {ExportTask::CopyFile, Type::Normal, u"copy_file.normal",
     "复制文件（普通截图）"},
    {ExportTask::CopyFile, Type::Scrolling, u"copy_file.scrolling",
     "复制文件（滚动截图）"},
    {ExportTask::AutoSave, Type::All, u"auto_save",
     "自动保存"},
    {ExportTask::AutoSave, Type::Normal, u"auto_save.normal",
     "自动保存（普通截图）"},
    {ExportTask::AutoSave, Type::Scrolling, u"auto_save.scrolling",
     "自动保存（滚动截图）"},
    {ExportTask::AutoSave, Type::FocusedWindow, u"auto_save.focused_window",
     "自动保存（焦点窗口）"},
    {ExportTask::AutoSave, Type::CurrentMonitor, u"auto_save.current_monitor",
     "自动保存（当前显示器）"},
};

bool supportsType(ExportTrigger trigger, ScreenshotType type) {
    if (type == Type::All || trigger == ExportTrigger::ScreenshotCopy)
        return true;
    switch (trigger) {
    case ExportTrigger::ScreenshotSave:
    case ExportTrigger::ScreenshotPrint:
    case ExportTrigger::ScreenshotAirDrop:
        return type == Type::Normal || type == Type::Scrolling;
    default:
        return false;
    }
}
} // namespace

const QList<ExportTaskOption>& exportTaskOptions(ExportTrigger trigger) {
    static const auto byTrigger = [] {
        std::array<QList<ExportTaskOption>, exportTaskRows.size()> rows;
        for (const auto& row : exportTaskRows) {
            auto& allowed = rows.at(static_cast<size_t>(row.trigger));
            for (const auto& option : options)
                if (row.allowed.testFlag(option.task) && supportsType(row.trigger, option.type))
                    allowed.append(option);
        }
        return rows;
    }();
    return byTrigger.at(static_cast<size_t>(trigger));
}

QString exportTaskScopedKey(ExportTrigger trigger) {
    if (!supportsType(trigger, Type::Normal))
        return {};
    return exportTaskRow(trigger).key + QStringLiteral("_scoped");
}

QStringList exportTaskScopedOptionIds(ExportTrigger trigger) {
    QStringList ids;
    for (const auto& option : exportTaskOptions(trigger))
        if (option.type != Type::All)
            ids.append(option.id.toString());
    return ids;
}

ExportTasks resolveExportTasks(ExportTrigger trigger, ScreenshotType type, const QStringList& ids) {
    if (!supportsType(trigger, type))
        return {};
    ExportTasks tasks;
    for (const auto& option : exportTaskOptions(trigger)) {
        if ((option.type == ScreenshotType::All || option.type == type) && ids.contains(option.id))
            tasks |= option.task;
    }
    return tasks;
}

QStringList exportTaskIds(ExportTasks tasks) {
    QStringList ids;
    for (const auto& option : options)
        if (option.type == Type::All && tasks.testFlag(option.task))
            ids.append(option.id.toString());
    return ids;
}
} // namespace snow_shot::storage
