#include "snow_shot/presentation/screenshotrecognitionfileexport.h"
#include "snow_shot/storage/exportfilename.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QSaveFile>

#include <limits>

namespace {
QString message(const char* source) {
    return QCoreApplication::translate("ScreenshotRecognitionFileExport", source);
}

ScreenshotRecognitionFileSaveResult outputAlreadyExists() {
    return {{},
            message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                      "An output file already exists")),
            false,
            true};
}

QStringList existingPaths(const QStringList& paths) {
    QStringList existing;
    for (const QString& path : paths) {
        if (QFileInfo::exists(path))
            existing.push_back(path);
    }
    return existing;
}
} // namespace

QString ScreenshotRecognitionFileExport::pathForSelectedFilter(const QString& path,
                                                               const QString& filter) {
    if (filter.contains(QStringLiteral("(*.txt)"))) {
        const auto info = QFileInfo(path);
        return info.dir().filePath(info.completeBaseName() + QStringLiteral(".txt"));
    }
    return path;
}

QString ScreenshotRecognitionFileExport::extension(ScreenshotRecognitionFileKind kind) {
    Q_UNUSED(kind)
    return QStringLiteral("txt");
}

QString ScreenshotRecognitionFileExport::dialogFilter(ScreenshotRecognitionFileKind kind) {
    Q_UNUSED(kind)
    return message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport", "Text document (*.txt)"));
}

QString ScreenshotRecognitionFileExport::normalizedPath(const QString& path,
                                                        ScreenshotRecognitionFileKind kind) {
    QString normalized = QDir::cleanPath(path.trimmed());
    if (path.trimmed().isEmpty())
        return {};
    const QString fileName = QFileInfo(normalized).fileName();
    const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
    if (dot > 0 && dot + 1 < fileName.size())
        normalized.chop(fileName.size() - dot);
    else if (normalized.endsWith(QLatin1Char('.')))
        normalized.chop(1);
    return normalized + QLatin1Char('.') + extension(kind);
}

QStringList
ScreenshotRecognitionFileExport::outputPaths(const QString& primaryPath,
                                             const ScreenshotRecognitionFileSnapshot& snapshot) {
    Q_UNUSED(snapshot)
    return primaryPath.isEmpty() ? QStringList{} : QStringList{primaryPath};
}

bool ScreenshotRecognitionFileExport::confirmOverwrite(QWidget* owner, const QStringList& paths) {
    const QStringList existing = existingPaths(paths);
    if (existing.isEmpty())
        return true;
    QMessageBox dialog(
        QMessageBox::Question,
        message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport", "Replace existing files?")),
        message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                  "Replace the existing file(s)?\n%1"))
            .arg(existing.join(QLatin1Char('\n'))),
        QMessageBox::Yes | QMessageBox::No, owner);
    dialog.setOption(QMessageBox::Option::DontUseNativeDialog);
    dialog.button(QMessageBox::Yes)
        ->setText(message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport", "Replace")));
    dialog.button(QMessageBox::No)
        ->setText(message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport", "Cancel")));
    dialog.setDefaultButton(QMessageBox::No);
    return dialog.exec() == QMessageBox::Yes;
}

qint64 ScreenshotRecognitionFileExport::estimatedWorkingBytes(
    const ScreenshotRecognitionFileSnapshot& snapshot) {
    constexpr auto maximum = std::numeric_limits<qint64>::max();
    constexpr qint64 bytesPerCodeUnit = 3;
    const qint64 codeUnits = snapshot.source.size();
    return codeUnits >= maximum / bytesPerCodeUnit ? maximum : codeUnits * bytesPerCodeUnit + 1;
}

QString ScreenshotRecognitionFileExport::noResultMessage() {
    return QCoreApplication::translate("ScreenshotRecognitionFileExport",
                                       "No recognition result is available to save.");
}

ScreenshotRecognitionFileKind
ScreenshotRecognitionFileExport::kindForPath(ScreenshotRecognitionFileKind kind,
                                             const QString& path) {
    Q_UNUSED(path)
    return kind;
}

ScreenshotRecognitionFileSaveResult
ScreenshotRecognitionFileExport::saveToPath(const ScreenshotRecognitionFileSnapshot& snapshot,
                                            const QString& path, bool allowOverwrite,
                                            std::function<bool()> cancelled) {
    if (cancelled && cancelled())
        return {{}, {}, true};
    if (!snapshot.hasContent())
        return {{}, noResultMessage()};
    const QString primary = normalizedPath(path, snapshot.kind);
    if (primary.isEmpty())
        return {{},
                message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                          "No output file was selected"))};
    if (!allowOverwrite && QFileInfo::exists(primary))
        return outputAlreadyExists();
    if (!QDir().mkpath(QFileInfo(primary).absolutePath()))
        return {{},
                message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                          "The output directory could not be created"))};
    QSaveFile file(primary);
    if (!file.open(QIODevice::WriteOnly) || file.write(snapshot.source.toUtf8()) < 0 ||
        !file.commit()) {
        return {{},
                message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                          "The result file could not be published"))};
    }
    return {primary, {}};
}

ScreenshotRecognitionFileSaveResult
ScreenshotRecognitionFileExport::quickSave(const ScreenshotRecognitionFileSnapshot& snapshot,
                                           const QString& directory, const QString& baseName,
                                           std::function<bool()> cancelled) {
    if (cancelled && cancelled())
        return {{}, {}, true};
    if (!snapshot.hasContent())
        return {{}, noResultMessage()};
    if (directory.trimmed().isEmpty())
        return {{},
                message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                          "The save directory is not configured"))};
    if (baseName.isEmpty() || baseName.contains(QLatin1Char('/')) ||
        baseName.contains(QLatin1Char('\\')))
        return {{},
                message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                          "The screenshot filename format is invalid"))};
    const QString target = QDir::cleanPath(directory.trimmed());
    if (!QDir().mkpath(target))
        return {{},
                message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                          "The output directory could not be created"))};
    for (int suffix = 0; suffix < 1000000; ++suffix) {
        if (cancelled && cancelled())
            return {{}, {}, true};
        const QString ending = (suffix == 0 ? QString() : QStringLiteral("_%1").arg(suffix)) +
                               QLatin1Char('.') + extension(snapshot.kind);
        const QString stem = snow_shot::storage::composeExportFileName(baseName, ending);
        const QString path = QDir(target).filePath(stem);
        if (!QFileInfo::exists(path)) {
            const auto result = saveToPath(snapshot, path, false, cancelled);
            if (!result.filenameConflict)
                return result;
        }
    }
    return {{},
            message(QT_TRANSLATE_NOOP("ScreenshotRecognitionFileExport",
                                      "No available output filename was found"))};
}
