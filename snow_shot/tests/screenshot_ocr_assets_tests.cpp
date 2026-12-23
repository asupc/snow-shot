#include "snow_shot/presentation/screenshotocrassets.h"
#include "../src/presentation/ocr/screenshotocrprotocol.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdlib>
#include <functional>
#include <iostream>

namespace {
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
const QString kPlatform = QStringLiteral("macos-arm64");
#elif defined(Q_OS_MACOS)
const QString kPlatform = QStringLiteral("macos-x64");
#elif defined(Q_OS_WIN) && defined(Q_PROCESSOR_ARM_64)
const QString kPlatform = QStringLiteral("windows-arm64");
#else
const QString kPlatform = QStringLiteral("windows-x64");
#endif

const QString kRuntimeVersion =
    QString::fromLatin1(snow_shot::ocr::protocol::kRuntimeVersion);
const QString kSmallModelId = QStringLiteral("ppocrv6-small-463ea9f");
const QString kSmallDetector = QStringLiteral("PP-OCRv6_det_small.onnx");
const QString kSmallRecognizer = QStringLiteral("PP-OCRv6_rec_small.onnx");
const QString kSmallDictionary = QStringLiteral("ppocrv6_dict.txt");
const QString kParagraphModelId = QStringLiteral("line2para-1-2-956253e");
const QString kParagraphModelFile =
    QStringLiteral("line2para_1_2-epoch12-signed-1.625.onnx");

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool waitUntil(const std::function<bool()>& condition, int timeoutMs) {
    if (condition())
        return true;
    QEventLoop loop;
    QTimer poll;
    QTimer timeout;
    poll.setInterval(5);
    timeout.setSingleShot(true);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&]() {
        if (condition())
            loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    poll.start();
    timeout.start(timeoutMs);
    loop.exec();
    return condition();
}

void writeFile(const QString& path, const QByteArray& contents) {
    require(QDir().mkpath(QFileInfo(path).dir().absolutePath()),
            "OCR fixture directory should be writable");
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate),
            "OCR fixture file should be writable");
    require(file.write(contents) == contents.size(), "OCR fixture write should complete");
}

QJsonObject fileDescriptor(const QString& name, const QByteArray& contents) {
    return {
        {QStringLiteral("name"), name},
        {QStringLiteral("size"), contents.size()},
        {QStringLiteral("sha256"),
         QString::fromLatin1(
             QCryptographicHash::hash(contents, QCryptographicHash::Sha256).toHex())},
    };
}

void writeCompletionMarker(const QString& directory, const QString& component) {
    writeFile(QDir(directory).filePath(QStringLiteral(".complete.json")),
              QJsonDocument(QJsonObject{{QStringLiteral("schema"), 1},
                                        {QStringLiteral("component"), component}})
                  .toJson(QJsonDocument::Compact));
}

struct Fixture {
    explicit Fixture(QTemporaryDir& temporary)
#ifdef Q_OS_MACOS
        : runtimeRoot(QDir(temporary.path()).filePath(QStringLiteral("bundle/Contents/MacOS"))),
          offlineRoot(QDir(temporary.path())
                          .filePath(QStringLiteral("bundle/Contents/Resources/assets/ocr"))) {}
#else
        : offlineRoot(QDir(temporary.path()).filePath(QStringLiteral("assets/ocr"))) {}
#endif

#ifdef Q_OS_MACOS
    QString runtimeRoot;
#endif
    QString offlineRoot;
    QByteArray workerBytes = QByteArrayLiteral("worker");
    QByteArray runtimeManifestBytes = QByteArrayLiteral("runtime");
    QByteArray detectorBytes = QByteArrayLiteral("detector");
    QByteArray recognizerBytes = QByteArrayLiteral("recognizer");
    QByteArray dictionaryBytes = QByteArrayLiteral("dictionary");
    QByteArray paragraphBytes = QByteArrayLiteral("paragraph");
    bool omitSmallModel = false;
    bool omitParagraphModel = false;
    bool corruptDetector = false;
    QString smallModelId = kSmallModelId;

    QString runtimeDirectory() const {
#ifdef Q_OS_MACOS
        return runtimeRoot;
#else
        return QDir(offlineRoot).filePath(
            QStringLiteral("runtimes/%1/%2").arg(kRuntimeVersion, kPlatform));
#endif
    }

    QString workerName() const {
#ifdef Q_OS_MACOS
        return QStringLiteral("snow-ocr-process");
#else
        return QStringLiteral("snow-ocr-process-%1-%2.exe").arg(kRuntimeVersion, kPlatform);
#endif
    }

    void write() {
        require(QDir().mkpath(offlineRoot), "OCR offline root should be writable");
        const QString runtimeDirectoryPath = runtimeDirectory();
        const QString workerName = this->workerName();
        QByteArray worker = workerBytes;
#ifdef Q_OS_MACOS
#if defined(Q_PROCESSOR_ARM_64)
        worker = QByteArray::fromHex("cffaedfe0c000001") + QByteArray(24, '\0') + worker;
#else
        worker = QByteArray::fromHex("cffaedfe07000001") + QByteArray(24, '\0') + worker;
#endif
#endif
        writeFile(QDir(runtimeDirectoryPath).filePath(workerName), worker);
#ifndef Q_OS_MACOS
        writeFile(QDir(runtimeDirectoryPath).filePath(QStringLiteral("runtime-manifest.json")),
                  runtimeManifestBytes);
#endif
#ifdef Q_OS_MACOS
        require(QFile::setPermissions(QDir(runtimeDirectoryPath).filePath(workerName),
                                      QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner),
                "the bundled OCR worker should be executable");
#else
        writeCompletionMarker(runtimeDirectoryPath, kRuntimeVersion);
#endif

        const QString smallDirectory =
            QDir(offlineRoot).filePath(QStringLiteral("models/%1").arg(smallModelId));
        if (!omitSmallModel) {
            writeFile(QDir(smallDirectory).filePath(kSmallDetector),
                      corruptDetector ? QByteArrayLiteral("short") : detectorBytes);
            writeFile(QDir(smallDirectory).filePath(kSmallRecognizer), recognizerBytes);
            writeFile(QDir(smallDirectory).filePath(kSmallDictionary), dictionaryBytes);
            writeCompletionMarker(smallDirectory, smallModelId);
        }

        const QString paragraphDirectory =
            QDir(offlineRoot).filePath(QStringLiteral("models/%1").arg(kParagraphModelId));
        if (!omitParagraphModel) {
            writeFile(QDir(paragraphDirectory).filePath(kParagraphModelFile), paragraphBytes);
            writeCompletionMarker(paragraphDirectory, kParagraphModelId);
        }

        QJsonArray runtimeFiles{fileDescriptor(workerName, worker)};
#ifndef Q_OS_MACOS
        runtimeFiles.append(
            fileDescriptor(QStringLiteral("runtime-manifest.json"), runtimeManifestBytes));
#endif
        QJsonObject runtime{
            {QStringLiteral("version"), kRuntimeVersion},
            {QStringLiteral("platform"), kPlatform},
            {QStringLiteral("files"), runtimeFiles},
        };
#ifdef Q_OS_MACOS
        runtime.insert(QStringLiteral("delivery"), QStringLiteral("bundled"));
        runtime.insert(QStringLiteral("protocol"),
                       snow_shot::ocr::protocol::kProtocolVersion);
        runtime.insert(QStringLiteral("executable"), workerName);
#endif

        QJsonArray models;
        if (!omitSmallModel) {
            models.append(QJsonObject{
                {QStringLiteral("type"), QStringLiteral("small")},
                {QStringLiteral("id"), smallModelId},
                {QStringLiteral("detector"), kSmallDetector},
                {QStringLiteral("recognizer"), kSmallRecognizer},
                {QStringLiteral("dictionary"), kSmallDictionary},
                {QStringLiteral("files"),
                 QJsonArray{
                     fileDescriptor(kSmallDetector, detectorBytes),
                     fileDescriptor(kSmallRecognizer, recognizerBytes),
                     fileDescriptor(kSmallDictionary, dictionaryBytes),
                 }},
            });
        }
        QJsonArray paragraphFiles;
        if (!omitParagraphModel)
            paragraphFiles.append(fileDescriptor(kParagraphModelFile, paragraphBytes));
        const QJsonObject paragraphModel{
            {QStringLiteral("id"), kParagraphModelId},
            {QStringLiteral("files"), paragraphFiles},
        };
        const QJsonObject manifest{
            {QStringLiteral("schema"), 2},
            {QStringLiteral("default_model"), QStringLiteral("small")},
            {QStringLiteral("runtime"), runtime},
            {QStringLiteral("models"), models},
            {QStringLiteral("paragraph_model"), paragraphModel},
        };
        writeFile(QDir(offlineRoot).filePath(QStringLiteral("asset-manifest.json")),
                  QJsonDocument(manifest).toJson(QJsonDocument::Compact));
    }
};

ScreenshotOcrAssets::Options optionsFor(const Fixture& fixture, bool paragraph = false) {
#ifdef Q_OS_MACOS
    return {.offlineRoot = fixture.offlineRoot,
            .bundledRuntimeRoot = fixture.runtimeDirectory(),
            .paragraphGrouping = paragraph};
#else
    return {.offlineRoot = fixture.offlineRoot, .paragraphGrouping = paragraph};
#endif
}

void offlineSmallModelAndParagraphModelResolve() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary directory should be valid");
    Fixture fixture(temporary);
    fixture.write();

    ScreenshotOcrAssets assets(optionsFor(fixture));
    ScreenshotOcrResolvedAssets resolved;
    bool ready = false;
    bool failed = false;
    QObject::connect(&assets, &ScreenshotOcrAssets::ready, &assets,
                     [&](const ScreenshotOcrResolvedAssets& value) {
                         resolved = value;
                         ready = true;
                     });
    QObject::connect(&assets, &ScreenshotOcrAssets::failed, &assets,
                     [&](const QString&) { failed = true; });
    assets.prepare();
    require(waitUntil([&] { return ready || failed; }, 5000),
            "offline OCR assets should settle");
    require(ready && !failed, "verified local OCR assets should resolve");
    require(resolved.valid() && resolved.offline, "resolved OCR assets should be valid offline data");
    require(resolved.modelId == kSmallModelId, "OCR should always select the fixed Small model");
    require(QFileInfo(resolved.detectorModelPath).fileName() == kSmallDetector &&
                QFileInfo(resolved.recognizerModelPath).fileName() == kSmallRecognizer &&
                QFileInfo(resolved.dictionaryPath).fileName() == kSmallDictionary,
            "Small model paths should match the bundled descriptor");
    require(QFileInfo(resolved.processPath).isFile(), "the OCR worker should exist");

    ScreenshotOcrAssets paragraphAssets(optionsFor(fixture, true));
    ScreenshotOcrResolvedAssets paragraph;
    ready = false;
    QObject::connect(&paragraphAssets, &ScreenshotOcrAssets::ready, &paragraphAssets,
                     [&](const ScreenshotOcrResolvedAssets& value) {
                         paragraph = value;
                         ready = true;
                     });
    paragraphAssets.prepare();
    require(waitUntil([&] { return ready; }, 5000),
            "offline paragraph grouping assets should settle");
    require(paragraph.valid() && paragraph.modelId == kParagraphModelId &&
                QFileInfo(paragraph.paragraphModelPath).fileName() == kParagraphModelFile,
            "paragraph grouping should resolve only its local model");
}

void missingOrCorruptOfflineAssetsFailWithoutFallback() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary directory should be valid");
    Fixture fixture(temporary);
    fixture.corruptDetector = true;
    fixture.write();

    ScreenshotOcrAssets assets(optionsFor(fixture));
    bool ready = false;
    bool failed = false;
    QString error;
    QObject::connect(&assets, &ScreenshotOcrAssets::ready, &assets,
                     [&](const ScreenshotOcrResolvedAssets&) { ready = true; });
    QObject::connect(&assets, &ScreenshotOcrAssets::failed, &assets,
                     [&](const QString& value) {
                         error = value;
                         failed = true;
                     });
    assets.prepare();
    require(waitUntil([&] { return ready || failed; }, 5000),
            "corrupt offline OCR assets should settle");
    require(!ready && failed && !error.isEmpty(),
            "corrupt local OCR assets should fail instead of downloading a fallback");
}

void fixedSmallModelDescriptorIsRequired() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary directory should be valid");
    Fixture fixture(temporary);
    fixture.smallModelId = QStringLiteral("ppocrv6-medium-f5063c6");
    fixture.write();

    ScreenshotOcrAssets assets(optionsFor(fixture));
    bool ready = false;
    bool failed = false;
    QObject::connect(&assets, &ScreenshotOcrAssets::ready, &assets,
                     [&](const ScreenshotOcrResolvedAssets&) { ready = true; });
    QObject::connect(&assets, &ScreenshotOcrAssets::failed, &assets,
                     [&](const QString&) { failed = true; });
    assets.prepare();
    require(waitUntil([&] { return ready || failed; }, 5000),
            "unsupported model descriptor should settle");
    require(!ready && failed, "non-Small model descriptors should be rejected");
}

void missingSmallOrParagraphModelFails() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "temporary directory should be valid");
    Fixture fixture(temporary);
    fixture.omitSmallModel = true;
    fixture.write();

    ScreenshotOcrAssets assets(optionsFor(fixture));
    bool failed = false;
    QObject::connect(&assets, &ScreenshotOcrAssets::failed, &assets,
                     [&](const QString&) { failed = true; });
    assets.prepare();
    require(waitUntil([&] { return failed; }, 5000), "missing Small model should fail");
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    offlineSmallModelAndParagraphModelResolve();
    missingOrCorruptOfflineAssetsFailWithoutFallback();
    fixedSmallModelDescriptorIsRequired();
    missingSmallOrParagraphModelFails();
    return 0;
}