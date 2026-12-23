// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>

namespace snow_shot::presentation {

enum class PinnedWindowBatchExportAction {
    CopyFiles,
    SaveAsFile,
};

struct PinnedWindowBatchExportRequest final {
    PinnedWindowBatchExportAction action = PinnedWindowBatchExportAction::CopyFiles;
    QStringList recordIds;
};

} // namespace snow_shot::presentation
