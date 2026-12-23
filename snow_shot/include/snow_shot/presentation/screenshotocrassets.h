#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTOCRASSETS_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTOCRASSETS_H

#include <QObject>
#include <QString>

#include <memory>

enum class ScreenshotOcrAssetPhase {
    Unchecked,
    Verifying,
    ReadyOffline,
    Failed,
};

struct ScreenshotOcrAssetStatus {
    ScreenshotOcrAssetPhase phase = ScreenshotOcrAssetPhase::Unchecked;
    QString component = {};
    QString error = {};
};

struct ScreenshotOcrResolvedAssets {
    QString modelId;
    QString runtimeVersion;
    QString runtimeDirectory;
    QString processPath;
    QString detectorModelPath;
    QString recognizerModelPath;
    QString dictionaryPath;
    bool offline = true;
    QString paragraphModelPath;

    [[nodiscard]] bool valid() const;
};

// Resolves the local OCR runtime and the fixed Small model staged with the app.
// OCR never downloads models or connects to a remote service at runtime.
class ScreenshotOcrAssets final : public QObject {
    Q_OBJECT

  public:
    struct Options {
        // Directory containing the verified asset manifest and offline payload.
        QString offlineRoot;
        // macOS ships executable code with the app. Empty selects offlineRoot/../..
        // (the executable directory containing assets/ocr).
        QString bundledRuntimeRoot = {};
        // Acquire the paragraph-grouping model instead of the text recognizer.
        bool paragraphGrouping = false;
    };

    explicit ScreenshotOcrAssets(Options options, QObject* parent = nullptr);
    ~ScreenshotOcrAssets() override;

    void prepare();

  signals:
    void statusChanged(const ScreenshotOcrAssetStatus& status);
    void ready(const ScreenshotOcrResolvedAssets& assets);
    void failed(const QString& error);

  private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

Q_DECLARE_METATYPE(ScreenshotOcrAssetStatus)
Q_DECLARE_METATYPE(ScreenshotOcrResolvedAssets)

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTOCRASSETS_H
