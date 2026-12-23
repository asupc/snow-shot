#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTRECOGNITIONFILEEXPORT_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTRECOGNITIONFILEEXPORT_H

#include <QString>
#include <QStringList>

#include <functional>

class QWidget;

enum class ScreenshotRecognitionFileKind {
    Text,
    Qr,
};

struct ScreenshotRecognitionFileSnapshot {
    ScreenshotRecognitionFileKind kind = ScreenshotRecognitionFileKind::Text;
    QString source;

    [[nodiscard]] bool hasContent() const {
        return !source.isEmpty();
    }
};

struct ScreenshotRecognitionFileSaveResult {
    QString path;
    QString error;
    bool wasCancelled = false;
    bool filenameConflict = false;

    [[nodiscard]] bool succeeded() const {
        return !path.isEmpty() && error.isEmpty();
    }
};

class ScreenshotRecognitionFileExport final {
  public:
    [[nodiscard]] static QString noResultMessage();
    [[nodiscard]] static qint64
    estimatedWorkingBytes(const ScreenshotRecognitionFileSnapshot& snapshot);
    [[nodiscard]] static ScreenshotRecognitionFileKind
    kindForPath(ScreenshotRecognitionFileKind kind, const QString& path);
    [[nodiscard]] static QString pathForSelectedFilter(const QString& path, const QString& filter);
    [[nodiscard]] static QString extension(ScreenshotRecognitionFileKind kind);
    [[nodiscard]] static QString dialogFilter(ScreenshotRecognitionFileKind kind);
    [[nodiscard]] static QString normalizedPath(const QString& path,
                                                ScreenshotRecognitionFileKind kind);
    [[nodiscard]] static QStringList outputPaths(const QString& primaryPath,
                                                 const ScreenshotRecognitionFileSnapshot& snapshot);
    [[nodiscard]] static bool confirmOverwrite(QWidget* owner, const QStringList& paths);
    [[nodiscard]] static ScreenshotRecognitionFileSaveResult
    saveToPath(const ScreenshotRecognitionFileSnapshot& snapshot, const QString& path,
               bool allowOverwrite = false, std::function<bool()> cancelled = {});
    [[nodiscard]] static ScreenshotRecognitionFileSaveResult
    quickSave(const ScreenshotRecognitionFileSnapshot& snapshot, const QString& directory,
              const QString& baseName, std::function<bool()> cancelled = {});
};

#endif
