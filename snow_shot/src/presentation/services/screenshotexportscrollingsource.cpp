#include "snow_shot/presentation/screenshotexportartifact.h"

#include "snow_shot/presentation/screenshotscrollingsnapshot.h"

#include <utility>

ScreenshotExportSource
ScreenshotExportSource::fromScrollingSnapshot(ScreenshotScrollingSnapshot snapshot) {
    ScreenshotExportSource source;
    source.m_imageProducer = [snapshot](const ScreenshotExportCancellation& cancellation) mutable {
        return snapshot.materialize(
            [&cancellation] { return cancellation.isCancellationRequested(); });
    };
    source.m_rowSourceFactory = [snapshot](std::function<bool()> cancellationRequested) mutable {
        return snapshot.rowSource(std::move(cancellationRequested));
    };
    return source;
}
