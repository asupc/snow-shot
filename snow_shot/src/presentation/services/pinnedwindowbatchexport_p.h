// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "snow_shot/presentation/pinnedwindowbatchexport.h"
#include "snow_shot/presentation/screenshotpinnedimagesnapshot.h"
#include "../pinned/screenshotpinneddragexport.h"

class QObject;
class QWidget;

namespace snow_shot::presentation {

class PinnedWindowGroupManager;

void startPinnedWindowImageDrag(ScreenshotPinnedDragExport& drag, QStringList recordIds,
                                PinnedWindowGroupManager& pins,
                                ScreenshotPinnedDragExport::Completion completion,
                                std::function<bool()> canStart, QObject* gesture);

// The window owns the session. The returned object lives through the dialog and all queued work.
[[nodiscard]] QObject*
startPinnedWindowBatchExport(QWidget* owner, PinnedWindowBatchExportRequest request,
                             ScreenshotPinnedImageSnapshotRequest requestPinned);

} // namespace snow_shot::presentation
