// SPDX-License-Identifier: GPL-3.0-or-later
#include "snow_shot/presentation/screenshotrecognitionfileexport.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

QByteArray read(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

void write(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "open fixture output");
    require(file.write(bytes) == bytes.size() && file.flush(), "write fixture output");
}

void pathsAndFilters() {
    using Kind = ScreenshotRecognitionFileKind;
    require(ScreenshotRecognitionFileExport::extension(Kind::Text) == QStringLiteral("txt") &&
                ScreenshotRecognitionFileExport::extension(Kind::Qr) == QStringLiteral("txt"),
            "recognition results always use the text extension");
    for (const auto kind : {Kind::Text, Kind::Qr}) {
        require(ScreenshotRecognitionFileExport::dialogFilter(kind) ==
                    QStringLiteral("Text document (*.txt)"),
                "recognition results always use the text dialog filter");
        require(ScreenshotRecognitionFileExport::kindForPath(kind, QStringLiteral("result.md")) ==
                    kind,
                "recognition export kind must not infer removed document formats");
    }
    require(ScreenshotRecognitionFileExport::pathForSelectedFilter(
                QStringLiteral("C:/captures/result.html"), QStringLiteral("Text (*.txt)")) ==
                QStringLiteral("C:/captures/result.txt"),
            "selected text filter must normalize the path to .txt");
    require(ScreenshotRecognitionFileExport::pathForSelectedFilter(
                QStringLiteral("C:/captures/result.html"), QStringLiteral("HTML (*.html)")) ==
                QStringLiteral("C:/captures/result.html"),
            "unrelated filters must leave the explicit path untouched");
    require(ScreenshotRecognitionFileExport::normalizedPath(QString(), Kind::Text).isEmpty(),
            "an empty save path must remain invalid");
    require(ScreenshotRecognitionFileExport::normalizedPath(QStringLiteral("  result.md  "),
                                                             Kind::Text) ==
                QStringLiteral("result.txt"),
            "legacy output suffixes must normalize to .txt");
    require(ScreenshotRecognitionFileExport::normalizedPath(QStringLiteral("result."),
                                                             Kind::Qr) ==
                QStringLiteral("result.txt"),
            "a trailing separator before the suffix must normalize cleanly");
    require(ScreenshotRecognitionFileExport::normalizedPath(QStringLiteral("archive.tar.gz"),
                                                             Kind::Qr) ==
                QStringLiteral("archive.tar.txt"),
            "only the final suffix must be replaced with .txt");
    require(ScreenshotRecognitionFileExport::outputPaths(
                QStringLiteral("primary.txt"), {Kind::Text, QStringLiteral("data")}) ==
                QStringList{QStringLiteral("primary.txt")},
            "recognition export must publish one file");
    require(ScreenshotRecognitionFileExport::outputPaths(QString(), {}).isEmpty(),
            "an empty primary path has no outputs");
}

void snapshotOwnershipAndBudget() {
    using Kind = ScreenshotRecognitionFileKind;
    const ScreenshotRecognitionFileSnapshot empty{Kind::Text, {}};
    const ScreenshotRecognitionFileSnapshot text{Kind::Text, QStringLiteral("  \n")};
    const ScreenshotRecognitionFileSnapshot qr{Kind::Qr, QStringLiteral("a\n雪\nb")};
    require(!empty.hasContent() && text.hasContent() && qr.hasContent(),
            "only an empty source is considered missing content");
    require(!ScreenshotRecognitionFileExport::noResultMessage().isEmpty(),
            "missing results must provide user-visible guidance");
    require(ScreenshotRecognitionFileExport::estimatedWorkingBytes(empty) == 1 &&
                ScreenshotRecognitionFileExport::estimatedWorkingBytes(qr) ==
                    qr.source.size() * 3 + 1,
            "working bytes must bound UTF-8 expansion without allocating an output");
}

void saveTextAndQr() {
    using Kind = ScreenshotRecognitionFileKind;
    QTemporaryDir directory;
    require(directory.isValid(), "recognition save directory unavailable");
    const QString mixed = QStringLiteral("第一行\nsecond line\nemoji: 😀\n");
    for (const auto kind : {Kind::Text, Kind::Qr}) {
        const ScreenshotRecognitionFileSnapshot snapshot{kind, mixed};
        const QString requested = directory.filePath(
            QStringLiteral("nested/result-%1.html").arg(static_cast<int>(kind)));
        const auto saved = ScreenshotRecognitionFileExport::saveToPath(snapshot, requested);
        require(saved.succeeded() && QFileInfo(saved.path).suffix() == QStringLiteral("txt") &&
                    QFileInfo(saved.path).absolutePath() ==
                        QFileInfo(requested).absolutePath() &&
                    read(saved.path) == mixed.toUtf8(),
                "text and QR recognition results must publish one UTF-8 .txt file");
        require(!QFileInfo::exists(requested),
                "recognition export must not create legacy companion files");
    }
    const auto missing = ScreenshotRecognitionFileExport::saveToPath(
        {Kind::Text, {}}, directory.filePath(QStringLiteral("empty.txt")));
    require(!missing.succeeded() && !QFileInfo::exists(directory.filePath(QStringLiteral("empty.txt"))),
            "an empty recognition result must not create a file");
    const auto noPath = ScreenshotRecognitionFileExport::saveToPath(
        {Kind::Text, QStringLiteral("content")}, QString());
    require(!noPath.succeeded(), "saving without a target path must fail");
    const auto cancelled = ScreenshotRecognitionFileExport::saveToPath(
        {Kind::Qr, QStringLiteral("content")}, directory.filePath(QStringLiteral("cancelled.txt")),
        false, [] { return true; });
    require(cancelled.wasCancelled && !cancelled.succeeded() &&
                !QFileInfo::exists(directory.filePath(QStringLiteral("cancelled.txt"))),
            "a cancelled save must not create an output");
}

void overwriteAndPublicationFailures() {
    using Kind = ScreenshotRecognitionFileKind;
    QTemporaryDir directory;
    require(directory.isValid(), "overwrite fixture directory unavailable");
    const QString path = directory.filePath(QStringLiteral("result.txt"));
    write(path, QByteArrayLiteral("keep"));
    const ScreenshotRecognitionFileSnapshot snapshot{Kind::Qr, QStringLiteral("replacement")};
    const auto conflict = ScreenshotRecognitionFileExport::saveToPath(snapshot, path);
    require(!conflict.succeeded() && conflict.filenameConflict &&
                read(path) == QByteArrayLiteral("keep"),
            "an existing result file requires explicit overwrite permission");
    const auto overwritten = ScreenshotRecognitionFileExport::saveToPath(snapshot, path, true);
    require(overwritten.succeeded() && read(path) == snapshot.source.toUtf8(),
            "authorized overwrite must publish the new result");
    const QString blocked = directory.filePath(QStringLiteral("blocked.txt"));
    require(QDir().mkpath(blocked), "create blocked output directory");
    const auto failed = ScreenshotRecognitionFileExport::saveToPath(snapshot, blocked, true);
    require(!failed.succeeded() && QFileInfo(blocked).isDir() &&
                QDir(directory.path())
                    .entryList({QStringLiteral(".snow-shot-*")}, QDir::Files | QDir::Hidden)
                    .isEmpty(),
            "publication failure must preserve existing paths and leave no staging files");
}

void overwriteConfirmation() {
    using Kind = ScreenshotRecognitionFileKind;
    QTemporaryDir directory;
    require(directory.isValid(), "confirmation fixture directory unavailable");
    require(ScreenshotRecognitionFileExport::confirmOverwrite(nullptr, {}),
            "no existing outputs need no overwrite confirmation");
    const QString path = directory.filePath(QStringLiteral("exists.txt"));
    write(path, QByteArrayLiteral("old"));
    const auto answer = [](QMessageBox::StandardButton choice) {
        QTimer::singleShot(0, qApp, [choice] {
            for (auto* widget : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(widget))
                    box->button(choice)->click();
        });
    };
    answer(QMessageBox::No);
    require(!ScreenshotRecognitionFileExport::confirmOverwrite(nullptr, {path}),
            "overwrite confirmation must allow cancel");
    answer(QMessageBox::Yes);
    require(ScreenshotRecognitionFileExport::confirmOverwrite(nullptr, {path}),
            "overwrite confirmation must allow replacement");
}

void quickSaveNamesAndErrors() {
    using Kind = ScreenshotRecognitionFileKind;
    QTemporaryDir directory;
    require(directory.isValid(), "quick save directory unavailable");
    const ScreenshotRecognitionFileSnapshot snapshot{Kind::Qr, QStringLiteral("qr result")};
    const auto first =
        ScreenshotRecognitionFileExport::quickSave(snapshot, directory.path(), QStringLiteral("Auto"));
    require(first.succeeded() && QFileInfo(first.path).fileName() == QStringLiteral("Auto.txt") &&
                read(first.path) == snapshot.source.toUtf8(),
            "quick save must publish one text file using the configured stem");
    const auto second =
        ScreenshotRecognitionFileExport::quickSave(snapshot, directory.path(), QStringLiteral("Auto"));
    require(second.succeeded() && QFileInfo(second.path).fileName() == QStringLiteral("Auto_1.txt"),
            "quick save must choose the next suffix for an existing result");
    const auto third =
        ScreenshotRecognitionFileExport::quickSave(snapshot, directory.path(), QStringLiteral("Auto"));
    require(third.succeeded() && QFileInfo(third.path).fileName() == QStringLiteral("Auto_2.txt"),
            "quick save must continue past multiple existing results");
    require(!ScreenshotRecognitionFileExport::quickSave(snapshot, QString(), QStringLiteral("Auto"))
                 .succeeded(),
            "quick save requires a configured directory");
    require(!ScreenshotRecognitionFileExport::quickSave(snapshot, directory.path(), QString())
                 .succeeded(),
            "quick save requires a filename stem");
    for (const QString& invalid : {QStringLiteral("Auto/Name"), QStringLiteral("Auto\\Name")}) {
        require(!ScreenshotRecognitionFileExport::quickSave(snapshot, directory.path(), invalid)
                     .succeeded(),
                "quick save must reject path separators in the stem");
    }
    const auto missing =
        ScreenshotRecognitionFileExport::quickSave({Kind::Text, {}}, directory.path(),
                                                   QStringLiteral("Auto"));
    require(!missing.succeeded(), "quick save must reject empty results");
    int cancelChecks = 0;
    const auto cancelled = ScreenshotRecognitionFileExport::quickSave(
        snapshot, directory.path(), QStringLiteral("Cancelled"), [&] { return ++cancelChecks == 1; });
    require(cancelled.wasCancelled && cancelChecks == 1 &&
                !QFileInfo::exists(directory.filePath(QStringLiteral("Cancelled.txt"))),
            "quick save must stop before creating a cancelled output");
}
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    pathsAndFilters();
    snapshotOwnershipAndBudget();
    saveTextAndQr();
    overwriteAndPublicationFailures();
    overwriteConfirmation();
    quickSaveNamesAndErrors();
    std::cout << "Recognition file export tests passed\n";
    return 0;
}
