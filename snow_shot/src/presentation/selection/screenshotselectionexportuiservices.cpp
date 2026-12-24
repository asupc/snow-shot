#include "snow_shot/presentation/screenshotselectionexportuiservices.h"

#include <QApplication>

bool ScreenshotSelectionExportUiServices::publishClipboard(QObject* receiver,
                                                           ScreenshotClipboardPayload payload,
                                                           ClipboardCompletion completion) {
    return publishClipboard(receiver, std::move(payload), std::move(completion), 0);
}

bool ScreenshotSelectionExportUiServices::publishClipboard(QObject* receiver,
                                                           ScreenshotClipboardPayload payload,
                                                           ClipboardCompletion completion,
                                                           quint64 publicationId) {
    QClipboard* clipboard = QApplication::clipboard();
    if (clipboard == nullptr || receiver == nullptr) {
        return false;
    }
    const ScreenshotClipboardCommitHandle handle = m_clipboardScope.commit(
        clipboard, receiver, std::move(payload),
        [completion = std::move(completion)](ScreenshotClipboardCommitResult result) mutable {
            if (completion) {
                completion(result.published());
            }
        },
        publicationId);
    return handle.isValid();
}

void ScreenshotSelectionExportUiServices::cancelClipboardPublication() {
    m_clipboardScope.cancelAll();
}
