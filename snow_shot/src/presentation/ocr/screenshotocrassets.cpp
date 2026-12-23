#include "snow_shot/app/distribution.h"
#include "snow_shot/runtime/runtimeactivitytracker.h"
#include "snow_shot/presentation/screenshotocrassets.h"
#include "screenshotocrprotocol.h"

#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QThread>

#include <algorithm>
#include <optional>

namespace {
namespace protocol = snow_shot::ocr::protocol;
constexpr auto kManifestName = "asset-manifest.json";
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
constexpr auto kPlatform = "macos-arm64";
#elif defined(Q_OS_MACOS) && defined(Q_PROCESSOR_X86_64)
constexpr auto kPlatform = "macos-x64";
#elif defined(Q_OS_WIN) && defined(Q_PROCESSOR_ARM_64)
constexpr auto kPlatform = "windows-arm64";
#else
constexpr auto kPlatform = "windows-x64";
#endif
constexpr auto kInterruptedError = "OCR asset preparation was interrupted";
constexpr int kShutdownJoinTimeoutMs = 10'000;

bool interruptionRequested() {
    const QThread* thread = QThread::currentThread();
    return thread != nullptr && thread->isInterruptionRequested();
}

struct FileDescriptor {
    QString name;
    qint64 size = -1;
    QByteArray sha256;
};

struct ModelDescriptor {
    QString id;
    QString detector;
    QString recognizer;
    QString dictionary;
    QList<FileDescriptor> files;
};

struct Descriptor {
    bool bundled = false;
    QString executable;
    QString runtimeVersion;
    QString platform;
    QList<FileDescriptor> runtimeFiles;
    ModelDescriptor model;
    QJsonObject paragraphModel;
};

QString formatError(const QString& context, const QString& detail = {}) {
    return detail.isEmpty() ? context : QStringLiteral("%1: %2").arg(context, detail);
}

bool safeRelativePath(const QString& path) {
    const QString normalized = QDir::fromNativeSeparators(path);
    if (normalized.isEmpty() || normalized.startsWith(u'/') ||
        normalized.contains(QStringLiteral("//")) || normalized.contains(QChar(u'\0')) ||
        QDir::isAbsolutePath(normalized)) {
        return false;
    }
    const QStringList parts = normalized.split(u'/');
    return std::all_of(parts.cbegin(), parts.cend(), [](const QString& part) {
        return !part.isEmpty() && part != QStringLiteral(".") && part != QStringLiteral("..") &&
               !part.contains(QChar(u':'));
    });
}

QByteArray sha256File(const QString& path, QString* error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr)
            *error = file.errorString();
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    char buffer[256 * 1024];
    while (true) {
        if (interruptionRequested()) {
            if (error != nullptr)
                *error = QString::fromLatin1(kInterruptedError);
            return {};
        }
        const qint64 count = file.read(buffer, sizeof(buffer));
        if (count < 0) {
            if (error != nullptr)
                *error = file.errorString();
            return {};
        }
        if (count == 0)
            break;
        hash.addData(QByteArrayView(buffer, count));
    }
    return hash.result();
}

bool validateFileMetadata(const QString& path, const FileDescriptor& descriptor, QString* error) {
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink()) {
        if (error != nullptr)
            *error = QStringLiteral("missing file %1").arg(descriptor.name);
        return false;
    }
    if (descriptor.size < 0 || info.size() != descriptor.size) {
        if (error != nullptr) {
            *error = QStringLiteral("invalid size for %1 (expected %2, got %3)")
                         .arg(descriptor.name)
                         .arg(descriptor.size)
                         .arg(info.size());
        }
        return false;
    }
    return true;
}

bool verifyFile(const QString& path, const FileDescriptor& descriptor, QString* error) {
    if (!validateFileMetadata(path, descriptor, error))
        return false;
    QString hashError;
    const QByteArray actual = sha256File(path, &hashError);
    if (actual.isEmpty() || actual != descriptor.sha256) {
        if (error != nullptr) {
            *error = hashError.isEmpty()
                         ? QStringLiteral("invalid SHA-256 for %1").arg(descriptor.name)
                         : formatError(QStringLiteral("could not hash %1").arg(descriptor.name),
                                       hashError);
        }
        return false;
    }
    return true;
}

std::optional<FileDescriptor> parseFile(const QJsonObject& object, QString* error) {
    FileDescriptor result;
    result.name = object.value(QStringLiteral("name")).toString();
    result.size = object.value(QStringLiteral("size")).toInteger(-1);
    const QByteArray encodedSha256 =
        object.value(QStringLiteral("sha256")).toString().toLatin1().toLower();
    result.sha256 = QByteArray::fromHex(encodedSha256);
    if (!safeRelativePath(result.name) || result.size <= 0 || encodedSha256.size() != 64 ||
        result.sha256.size() != 32 || result.sha256.toHex() != encodedSha256) {
        if (error != nullptr)
            *error = QStringLiteral("invalid OCR asset file descriptor");
        return std::nullopt;
    }
    return result;
}

bool parseFiles(const QJsonArray& values, QList<FileDescriptor>* destination, QString* error) {
    for (const QJsonValue& value : values) {
        auto parsed = parseFile(value.toObject(), error);
        if (!parsed.has_value())
            return false;
        if (std::any_of(destination->cbegin(), destination->cend(),
                        [&](const auto& existing) {
                            return existing.name.compare(parsed->name, Qt::CaseInsensitive) == 0;
                        })) {
            if (error != nullptr)
                *error = QStringLiteral("duplicate OCR asset descriptor");
            return false;
        }
        destination->push_back(std::move(*parsed));
    }
    return true;
}

constexpr auto kSmallModelId = "ppocrv6-small-463ea9f";
constexpr auto kSmallDetector = "PP-OCRv6_det_small.onnx";
constexpr auto kSmallRecognizer = "PP-OCRv6_rec_small.onnx";
constexpr auto kSmallDictionary = "ppocrv6_dict.txt";
constexpr auto kParagraphModelId = "line2para-1-2-956253e";
constexpr auto kParagraphModelFile = "line2para_1_2-epoch12-signed-1.625.onnx";

std::optional<Descriptor> loadDescriptor(const QString& root, QString* error) {
    QFile file(QDir(root).filePath(QString::fromLatin1(kManifestName)));
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr)
            *error = formatError(QStringLiteral("OCR asset manifest is missing"), file.errorString());
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error != nullptr)
            *error = formatError(QStringLiteral("OCR asset manifest is invalid"),
                                 parseError.errorString());
        return std::nullopt;
    }

    const QJsonObject rootObject = document.object();
    const QJsonObject runtime = rootObject.value(QStringLiteral("runtime")).toObject();
    Descriptor result;
    result.paragraphModel = rootObject.value(QStringLiteral("paragraph_model")).toObject();
    result.runtimeVersion = runtime.value(QStringLiteral("version")).toString();
    result.platform = runtime.value(QStringLiteral("platform")).toString();
#ifdef Q_OS_MACOS
    result.bundled = true;
#endif
    result.executable = result.bundled
                            ? QStringLiteral("snow-ocr-process")
                            : QStringLiteral("snow-ocr-process-%1-%2.exe")
                                  .arg(result.runtimeVersion,
                                       QString::fromLatin1(kPlatform));
    if (rootObject.value(QStringLiteral("schema")).toInt() != (result.bundled ? 3 : 2) ||
        result.runtimeVersion != QLatin1StringView(protocol::kRuntimeVersion) ||
        result.platform != QString::fromLatin1(kPlatform) ||
        rootObject.value(QStringLiteral("default_model")).toString() !=
            QStringLiteral("small")) {
        if (error != nullptr)
            *error = QStringLiteral("unsupported OCR asset manifest version");
        return std::nullopt;
    }
    if (result.bundled) {
        if (runtime.value(QStringLiteral("delivery")).toString() != QStringLiteral("bundled") ||
            runtime.value(QStringLiteral("protocol")).toInt() !=
                snow_shot::ocr::protocol::kProtocolVersion ||
            runtime.value(QStringLiteral("executable")).toString() != result.executable ||
            runtime.contains(QStringLiteral("archive"))) {
            if (error != nullptr)
                *error = QStringLiteral("incompatible bundled OCR runtime");
            return std::nullopt;
        }
    }
    if (!parseFiles(runtime.value(QStringLiteral("files")).toArray(), &result.runtimeFiles,
                    error)) {
        return std::nullopt;
    }
    const auto contains = [](const QList<FileDescriptor>& files, const QString& name) {
        return std::any_of(files.cbegin(), files.cend(),
                           [&](const auto& item) { return item.name == name; });
    };
    if (result.runtimeFiles.size() != (result.bundled ? 1 : 2) ||
        !contains(result.runtimeFiles, result.executable) ||
        (!result.bundled &&
         !contains(result.runtimeFiles, QStringLiteral("runtime-manifest.json")))) {
        if (error != nullptr)
            *error = QStringLiteral("incomplete OCR asset manifest");
        return std::nullopt;
    }

    bool foundSmall = false;
    for (const QJsonValue& value : rootObject.value(QStringLiteral("models")).toArray()) {
        const QJsonObject object = value.toObject();
        if (object.value(QStringLiteral("type")).toString() != QStringLiteral("small"))
            continue;
        if (foundSmall) {
            if (error != nullptr)
                *error = QStringLiteral("duplicate OCR Small model descriptor");
            return std::nullopt;
        }
        foundSmall = true;
        result.model.id = object.value(QStringLiteral("id")).toString();
        result.model.detector = object.value(QStringLiteral("detector")).toString();
        result.model.recognizer = object.value(QStringLiteral("recognizer")).toString();
        result.model.dictionary = object.value(QStringLiteral("dictionary")).toString();
        if (result.model.id != QLatin1StringView(kSmallModelId) ||
            result.model.detector != QLatin1StringView(kSmallDetector) ||
            result.model.recognizer != QLatin1StringView(kSmallRecognizer) ||
            result.model.dictionary != QLatin1StringView(kSmallDictionary) ||
            !parseFiles(object.value(QStringLiteral("files")).toArray(), &result.model.files,
                        error)) {
            if (error != nullptr && error->isEmpty())
                *error = QStringLiteral("invalid OCR Small model descriptor");
            return std::nullopt;
        }
    }
    if (!foundSmall || result.model.files.size() != 3 ||
        !contains(result.model.files, result.model.detector) ||
        !contains(result.model.files, result.model.recognizer) ||
        !contains(result.model.files, result.model.dictionary)) {
        if (error != nullptr)
            *error = QStringLiteral("incomplete OCR Small model descriptor");
        return std::nullopt;
    }
    return result;
}

QString runtimeDirectory(const QString& root, const Descriptor& descriptor) {
    if (descriptor.bundled)
        return root;
    return QDir(root).filePath(
        QStringLiteral("runtimes/%1/%2").arg(descriptor.runtimeVersion, descriptor.platform));
}

QString modelDirectory(const QString& root, const QString& modelId) {
    return QDir(root).filePath(QStringLiteral("models/%1").arg(modelId));
}

bool validateCompletionMarker(const QString& directory, const QString& component, QString* error) {
    QFile marker(QDir(directory).filePath(QStringLiteral(".complete.json")));
    if (!marker.open(QIODevice::ReadOnly)) {
        if (error != nullptr)
            *error = QStringLiteral("missing completion marker for %1").arg(component);
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(marker.readAll());
    const QJsonObject object = document.object();
    if (!document.isObject() || object.value(QStringLiteral("schema")).toInt() != 1 ||
        object.value(QStringLiteral("component")).toString() != component) {
        if (error != nullptr)
            *error = QStringLiteral("invalid completion marker for %1").arg(component);
        return false;
    }
    return true;
}

bool validateComponent(const QString& directory, const QList<FileDescriptor>& files,
                       const QString& component, bool requireMarker, QString* error) {
    const bool filesValid =
        std::all_of(files.cbegin(), files.cend(), [&](const FileDescriptor& file) {
            return validateFileMetadata(QDir(directory).filePath(file.name), file, error);
        });
    return filesValid && (!requireMarker || validateCompletionMarker(directory, component, error));
}

bool verifyComponentIntegrity(const QString& directory, const QList<FileDescriptor>& files,
                              QString* error) {
    return std::all_of(files.cbegin(), files.cend(), [&](const FileDescriptor& file) {
        return verifyFile(QDir(directory).filePath(file.name), file, error);
    });
}

bool validateBundledRuntime(const QString& directory, const Descriptor& descriptor,
                            QString* error) {
    if (!validateComponent(directory, descriptor.runtimeFiles, descriptor.runtimeVersion, false,
                           error) ||
        !QFileInfo(QDir(directory).filePath(descriptor.executable)).isExecutable()) {
        return false;
    }
#ifdef Q_OS_MACOS
#if defined(Q_PROCESSOR_ARM_64)
    const QByteArray expectedHeader = QByteArray::fromHex("cffaedfe0c000001");
#else
    const QByteArray expectedHeader = QByteArray::fromHex("cffaedfe07000001");
#endif
    for (const auto& item : descriptor.runtimeFiles) {
        QFile file(QDir(directory).filePath(item.name));
        if (!file.open(QIODevice::ReadOnly))
            return false;
        const QByteArray header = file.read(32);
        if (header.size() != 32 || header.first(8) != expectedHeader)
            return false;
    }
#endif
    return true;
}

ScreenshotOcrResolvedAssets resolved(const QString& runtimeRoot, const QString& modelRoot,
                                     const Descriptor& descriptor, const ModelDescriptor& model,
                                     bool paragraph) {
    ScreenshotOcrResolvedAssets result;
    result.modelId = model.id;
    result.runtimeVersion = descriptor.runtimeVersion;
    result.runtimeDirectory = runtimeDirectory(runtimeRoot, descriptor);
    result.processPath = QDir(result.runtimeDirectory).filePath(descriptor.executable);
    const QString models = modelDirectory(modelRoot, model.id);
    if (paragraph) {
        result.paragraphModelPath = QDir(models).filePath(model.files.front().name);
    } else {
        result.detectorModelPath = QDir(models).filePath(model.detector);
        result.recognizerModelPath = QDir(models).filePath(model.recognizer);
        result.dictionaryPath = QDir(models).filePath(model.dictionary);
    }
    result.offline = true;
    return result;
}
} // namespace

bool ScreenshotOcrResolvedAssets::valid() const {
    return !modelId.isEmpty() && !runtimeVersion.isEmpty() && QFileInfo(processPath).isFile() &&
           (!paragraphModelPath.isEmpty() ? QFileInfo(paragraphModelPath).isFile()
                                          : QFileInfo(detectorModelPath).isFile() &&
                                                QFileInfo(recognizerModelPath).isFile() &&
                                                QFileInfo(dictionaryPath).isFile());
}

class ScreenshotOcrAssets::Impl final {
  public:
    Impl(ScreenshotOcrAssets* owner, Options options)
        : m_owner(owner), m_options(std::move(options)) {}
    ~Impl() {
        if (m_thread == nullptr)
            return;
        m_thread->requestInterruption();
        m_thread->quit();
        if (!m_thread->wait(kShutdownJoinTimeoutMs)) {
            qWarning() << "the OCR asset worker is still running after"
                       << kShutdownJoinTimeoutMs << "ms; waiting for it to finish";
            m_thread->wait();
        }
        delete m_thread;
    }

    void prepare() {
        if (m_thread != nullptr) {
            m_prepareRequested = true;
            return;
        }
        m_prepareRequested = false;
        setStatus({ScreenshotOcrAssetPhase::Verifying, QStringLiteral("assets"), {}});
        const Options options = m_options;
        QPointer<ScreenshotOcrAssets> owner(m_owner);
        m_thread = QThread::create(snow_shot::runtime::trackRuntimeWork([this, owner, options]() {
            QString error;
            ScreenshotOcrResolvedAssets assets;
            const bool success = acquire(options, &assets, &error);
            if (owner == nullptr)
                return;
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QMetaObject::invokeMethod(
                owner,
                snow_shot::runtime::trackRuntimeWork(
                    [this, owner, success, assets, error]() {
                        if (owner == nullptr)
                            return;
                        if (success) {
                            setStatus(
                                {ScreenshotOcrAssetPhase::ReadyOffline, QStringLiteral("assets"), {}});
                            emit owner->ready(assets);
                        } else {
                            setStatus({ScreenshotOcrAssetPhase::Failed,
                                       QStringLiteral("assets"), error});
                            emit owner->failed(error);
                        }
                    }),
                Qt::QueuedConnection);
        }));
        QObject::connect(m_thread, &QThread::finished, m_owner, [this]() {
            if (m_thread == nullptr)
                return;
            m_thread->wait();
            delete m_thread;
            m_thread = nullptr;
            if (m_prepareRequested)
                prepare();
        });
        m_thread->start();
    }

  private:
    void setStatus(ScreenshotOcrAssetStatus status) {
        emit m_owner->statusChanged(status);
    }

    bool acquire(const Options& options, ScreenshotOcrResolvedAssets* assets, QString* error) {
        auto descriptor = loadDescriptor(options.offlineRoot, error);
        if (!descriptor.has_value())
            return false;

        const QString runtimeRoot =
            descriptor->bundled
                ? (options.bundledRuntimeRoot.isEmpty()
                       ? QDir::cleanPath(QDir(options.offlineRoot).absoluteFilePath(QStringLiteral("../..")))
                       : options.bundledRuntimeRoot)
                : options.offlineRoot;
        QString validationError;
        const bool runtimeValid =
            descriptor->bundled
                ? validateBundledRuntime(runtimeRoot, *descriptor, &validationError)
                : validateComponent(runtimeDirectory(runtimeRoot, *descriptor),
                                    descriptor->runtimeFiles, descriptor->runtimeVersion, true,
                                    &validationError);
        if (!runtimeValid) {
            if (error != nullptr)
                *error = formatError(QStringLiteral("OCR runtime is unavailable"), validationError);
            return false;
        }
        const bool storeManaged = snow_shot::app::distribution::isStoreManaged();
        if (storeManaged) {
            if (!verifyComponentIntegrity(runtimeDirectory(runtimeRoot, *descriptor),
                                          descriptor->runtimeFiles, &validationError)) {
                if (error != nullptr)
                    *error = formatError(QStringLiteral("store_runtime_invalid"), validationError);
                return false;
            }
        }
        if (descriptor->bundled && !runtimeValid) {
            if (error != nullptr)
                *error = QStringLiteral("bundled_runtime_invalid");
            return false;
        }

        ModelDescriptor model;
        bool paragraph = false;
        if (options.paragraphGrouping) {
            paragraph = true;
            const auto object = descriptor->paragraphModel;
            const auto files = object.value(QStringLiteral("files")).toArray();
            if (object.value(QStringLiteral("id")).toString() !=
                    QLatin1StringView(kParagraphModelId) ||
                files.size() != 1) {
                if (error != nullptr)
                    *error = QStringLiteral("invalid paragraph model descriptor");
                return false;
            }
            auto file = parseFile(files.first().toObject(), error);
            if (!file || file->name != QLatin1StringView(kParagraphModelFile))
                return false;
            model.id = kParagraphModelId;
            model.files.push_back(std::move(*file));
        } else {
            model = descriptor->model;
        }
        const QString modelsRoot = options.offlineRoot;
        if (!validateComponent(modelDirectory(modelsRoot, model.id), model.files, model.id, true,
                               &validationError)) {
            if (error != nullptr)
                *error = formatError(QStringLiteral("OCR model is unavailable"), validationError);
            return false;
        }
        if (storeManaged &&
            !verifyComponentIntegrity(modelDirectory(modelsRoot, model.id), model.files,
                                      &validationError)) {
            if (error != nullptr)
                *error = formatError(QStringLiteral("OCR model integrity check failed"),
                                     validationError);
            return false;
        }
        *assets = resolved(runtimeRoot, modelsRoot, *descriptor, model, paragraph);
        return true;
    }

    ScreenshotOcrAssets* m_owner = nullptr;
    Options m_options;
    QThread* m_thread = nullptr;
    bool m_prepareRequested = false;
};

ScreenshotOcrAssets::ScreenshotOcrAssets(Options options, QObject* parent)
    : QObject(parent), m_impl(std::make_unique<Impl>(this, std::move(options))) {}
ScreenshotOcrAssets::~ScreenshotOcrAssets() = default;

void ScreenshotOcrAssets::prepare() {
    m_impl->prepare();
}
