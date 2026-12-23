// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "snow_shot/presentation/screenshotencodedexport.h"
#include "snow_shot/storage/exporttasks.h"

#include <QDateTime>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

// Freeze preferences before an asynchronous primary action. The caller supplies only a
// confirmed result. No destination invoked here is a user-command entry point.
struct ScreenshotExportTasks {
    using Artifact = std::shared_ptr<ScreenshotExportArtifact>;
    using Trigger = snow_shot::storage::ExportTrigger;
    using Task = snow_shot::storage::ExportTask;

    static ScreenshotExportTasks
    capture(Trigger trigger, snow_shot::storage::ExportTasks excluded = {},
            snow_shot::storage::ScreenshotType type = snow_shot::storage::ScreenshotType::All);
    void deferClipboardPublication();
    void run(QObject* owner, Artifact image, ScreenshotEncodedExport file = {}) const;
    snow_shot::storage::ExportTasks selected;
    Trigger trigger{};
    ScreenshotExportOptions options;
    QString directory;
    QDateTime requestedAt;
    snow_shot::storage::ScreenshotExportContext exportContext;
    bool clipboardFile = false;
    ScreenshotClipboardService::PublicationId clipboardPublication = 0;
    Artifact pinSource;
    std::function<void(Artifact)> pin;
    std::function<void(QString)> reportError;
};
