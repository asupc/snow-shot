#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/storageusagetracker.h"
#include "snow_shot/app/distribution.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QScopeGuard>
#include <QStandardPaths>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <system_error>
#include <utility>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winioctl.h>
#include <cstring>
#endif

namespace storage = snow_shot::storage;

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void writeBytes(const QString& path, qint64 size) {
    require(QDir().mkpath(QFileInfo(path).absolutePath()), "failed to create test directory");
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "failed to open test file");
    const QByteArray payload(size, 'x');
    require(file.write(payload) == payload.size(), "failed to write test file");
    file.close();
}

void setLastModified(const QString& path, const QDateTime& when) {
    namespace fs = std::filesystem;
    const auto systemMoment =
        std::chrono::system_clock::time_point{std::chrono::milliseconds(when.toMSecsSinceEpoch())};
#if __cpp_lib_chrono >= 201907L
    const auto moment = std::chrono::clock_cast<fs::file_time_type::clock>(systemMoment);
#else
    // libc++ provides the file-clock conversion but not C++20 clock_cast yet.
    const auto moment = fs::file_time_type::clock::from_sys(systemMoment);
#endif
    std::error_code error;
    fs::last_write_time(fs::path(path.toStdWString()), moment, error);
    require(!error, "failed to set test file timestamp");
}

struct UsageRecorder {
    std::mutex mutex;
    std::vector<storage::AppStorageUsage> usages;
    std::vector<std::pair<storage::StorageCacheKind, storage::StorageResult>> clears;

    storage::StorageUsageTrackerOptions::Callbacks callbacks() {
        return {
            [this](const storage::AppStorageUsage& usage) {
                std::lock_guard<std::mutex> lock(mutex);
                usages.push_back(usage);
            },
            [this](storage::StorageCacheKind kind, const storage::StorageResult& result) {
                std::lock_guard<std::mutex> lock(mutex);
                clears.push_back({kind, result});
            },
        };
    }
};

struct TrackerDirs {
    QTemporaryDir temporary;
    QString appData;
    QString recordingTemp;

    TrackerDirs()
        : appData(QDir(temporary.path()).filePath(QStringLiteral("app-data"))),
          recordingTemp(QDir(temporary.path()).filePath(QStringLiteral("recordings"))) {
        require(temporary.isValid(), "failed to create tracker test directory");
    }
};

storage::StorageUsageTrackerOptions
trackerOptions(const TrackerDirs& dirs, storage::StorageUsageTrackerOptions::Callbacks callbacks,
               const QDateTime& cutoff = QDateTime::currentDateTime()) {
    storage::StorageUsageTrackerOptions options;
    options.appDataDirectory = dirs.appData;
    options.recordingTempDirectory = dirs.recordingTemp;
    options.activeFileCutoff = cutoff;
    options.callbacks = std::move(callbacks);
    return options;
}

void scanCategorizesAppOwnedLocations() {
    TrackerDirs dirs;
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("pinned_windows_v2/index.json")), 25);
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("assets/ocr/model.onnx")), 200);
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("config.json")), 10);
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("stray.log")), 5);
    writeBytes(QDir(dirs.recordingTemp).filePath(QStringLiteral("bundle.bin")), 40);
    const QString logs = QDir(dirs.appData).filePath(QStringLiteral("logs"));
    const QString fallback = QDir(dirs.temporary.path()).filePath(QStringLiteral("fallback-logs"));
    writeBytes(QDir(logs).filePath(QStringLiteral("today.log")), 17);
    writeBytes(QDir(fallback).filePath(QStringLiteral("crashes/report.dmp")), 23);

    UsageRecorder recorder;
    {
        auto options = trackerOptions(dirs, recorder.callbacks());
        options.diagnosticsDirectories = {logs, logs, fallback, fallback,
                                          QDir(fallback).filePath(QStringLiteral("crashes"))};
        storage::StorageUsageTracker tracker(options);
        tracker.requestRefresh();
        tracker.drain();
        const storage::AppStorageUsage usage = tracker.usage();
        require(!usage.scanning, "a drained tracker must not report scanning");
        require(usage.pinnedWindowBytes == 25, "pinned window bytes must match payload");
        require(usage.ocrAssetBytes == 200, "ocr asset bytes must match payload");
        require(usage.recordingTempBytes == 40, "recording temp bytes must match payload");
        require(usage.otherBytes == 15, "other bytes must cover config and stray files");
        require(usage.diagnosticsBytes == 40, "fallback diagnostics are counted exactly once");
        require(usage.totalBytes() == 320, "total bytes must be the sum of all categories");
    }

    std::lock_guard<std::mutex> lock(recorder.mutex);
    require(recorder.usages.size() >= 2,
            "a scan must publish a scanning snapshot and a final snapshot");
    require(recorder.usages.front().scanning, "the first published snapshot must be scanning");
    require(!recorder.usages.back().scanning && recorder.usages.back().totalBytes() == 320,
            "the last published snapshot must carry the final usage");
}

void legacyLogsOutsideConfiguredRootsAreNotScanned() {
    TrackerDirs dirs;
    const QString legacy = QDir(dirs.appData).filePath(QStringLiteral("logs"));
    const QString current = dirs.temporary.filePath(QStringLiteral("roaming/logs"));
    writeBytes(QDir(legacy).filePath(QStringLiteral("old.log")), 99);
    writeBytes(QDir(current).filePath(QStringLiteral("current.log")), 17);
    QStringList observed;
    auto options = trackerOptions(dirs, {});
    options.diagnosticsDirectories = {current, QDir(current).filePath(QStringLiteral("crashes"))};
    options.directoryScanObserved = [&](const QString& path) { observed.append(path); };
    storage::StorageUsageTracker tracker(options);
    tracker.requestRefresh();
    tracker.drain();
    require(tracker.usage().diagnosticsBytes == 17 && !observed.contains(legacy) &&
                QFileInfo(QDir(legacy).filePath(QStringLiteral("old.log"))).size() == 99,
            "usage only scans the configured diagnostic roots and leaves legacy logs untouched");
}

void constructionDefersScanningUntilRefresh() {
    TrackerDirs dirs;
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("config.json")), 10);

    UsageRecorder recorder;
    storage::StorageUsageTracker tracker(trackerOptions(dirs, recorder.callbacks()));
    tracker.drain();
    const storage::AppStorageUsage idle = tracker.usage();
    require(!idle.scanning && idle.totalBytes() == 0,
            "a fresh tracker must not scan or report usage before a refresh");
    {
        std::lock_guard<std::mutex> lock(recorder.mutex);
        require(recorder.usages.empty(), "a fresh tracker must not publish usage before a refresh");
    }

    tracker.requestRefresh();
    tracker.drain();
    require(tracker.usage().totalBytes() == 10,
            "the first refresh must scan every app-owned location");
}

void workerRestartsAfterGoingIdle() {
    TrackerDirs dirs;
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("config.json")), 10);
    UsageRecorder recorder;
    storage::StorageUsageTracker tracker(trackerOptions(dirs, recorder.callbacks()));
    for (int round = 0; round < 3; ++round) {
        tracker.requestRefresh();
        tracker.drain();
    }
    require(tracker.usage().otherBytes == 10,
            "refreshes submitted after an idle gap must respawn the worker and scan");

    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("extra.bin")), 20);
    tracker.requestRefresh();
    tracker.drain();
    require(tracker.usage().otherBytes == 30, "a respawned worker must observe new files");
}

void missingLocationsReportZeroUsage() {
    TrackerDirs dirs;
    UsageRecorder recorder;
    storage::StorageUsageTracker tracker(trackerOptions(dirs, recorder.callbacks()));
    tracker.requestRefresh();
    tracker.drain();
    const storage::AppStorageUsage usage = tracker.usage();
    require(!usage.scanning && usage.totalBytes() == 0 && usage.pinnedWindowBytes == 0 &&
                usage.ocrAssetBytes == 0 && usage.recordingTempBytes == 0 && usage.otherBytes == 0,
            "missing locations must report zero usage");
}

void emptyLocationsDoNotInspectOrClearTheWorkingDirectory() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "empty-location fixture must be available");
    const QString previousDirectory = QDir::currentPath();
    const auto restoreDirectory = qScopeGuard([&] { QDir::setCurrent(previousDirectory); });
    require(QDir::setCurrent(temporary.path()), "empty-location fixture must become current");
    const QString recording = temporary.filePath(QStringLiteral("keep/session.pcm"));
    writeBytes(recording, 13);
    storage::StorageUsageTrackerOptions options;
    options.diagnosticsDirectories = {QString()};
    storage::StorageUsageTracker tracker(options);
    tracker.requestRefresh();
    tracker.drain();
    require(tracker.usage().totalBytes() == 0,
            "unavailable locations must not scan the current directory");
    const auto recordings = tracker.requestClear(storage::StorageCacheKind::RecordingTemp);
    tracker.drain();
    require(recordings.get().success && QFile::exists(recording),
            "unavailable locations must not delete current-directory files");
}

void nestedCachesAreCountedOnce() {
    TrackerDirs dirs;
    dirs.recordingTemp = QDir(dirs.appData).filePath(QStringLiteral("cache/recordings"));
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("config.json")), 7);
    writeBytes(QDir(dirs.recordingTemp).filePath(QStringLiteral("session.pcm")), 13);
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("cache/clipboard/export.png")), 17);
    storage::StorageUsageTracker tracker(trackerOptions(dirs, {}));
    tracker.requestRefresh();
    tracker.drain();
    const auto usage = tracker.usage();
    require(usage.recordingTempBytes == 13 && usage.otherBytes == 24 && usage.totalBytes() == 37,
            "nested caches must retain their category without double counting app data");
}

void defaultCachesFollowTheDistributionPolicy() {
    namespace distribution = snow_shot::app::distribution;
    if (!distribution::isStoreManaged()) {
        const QString storageRoot =
            storage::ApplicationStorage::resolveDirectory().effectiveDirectory;
        require(!storageRoot.isEmpty() &&
                    storage::StorageUsageTracker::defaultRecordingTempDirectory() ==
                        QDir(storageRoot).filePath(QStringLiteral("cache/recordings")),
                "standalone recording cache default must live under the executable data directory");
        return;
    }
    QTemporaryDir temporary;
    require(temporary.isValid(), "Store cache fixture must be available");
    const bool hadLocal = qEnvironmentVariableIsSet("LOCALAPPDATA");
    const QByteArray previousLocal = qgetenv("LOCALAPPDATA");
    const auto restoreLocal = qScopeGuard([&] {
        if (hadLocal)
            qputenv("LOCALAPPDATA", previousLocal);
        else
            qunsetenv("LOCALAPPDATA");
    });
    require(qputenv("LOCALAPPDATA", temporary.path().toUtf8()),
            "Store cache LOCALAPPDATA fixture must be set");
    const QString localState = distribution::writableDataDirectory();
    const QString cache = QDir(localState).filePath(QStringLiteral("cache"));
    const QString recordings = storage::StorageUsageTracker::defaultRecordingTempDirectory();
    require(!localState.isEmpty() &&
                recordings == QDir(cache).filePath(QStringLiteral("recordings")),
            "Store cache must remain inside the stable package LocalState directory");
    const QString nativeRecording = temporary.filePath(QStringLiteral("native/recordings/a.pcm"));
    writeBytes(nativeRecording, 23);
    writeBytes(QDir(recordings).filePath(QStringLiteral("a.pcm")), 13);
    storage::StorageUsageTrackerOptions options;
    options.appDataDirectory = localState;
    options.recordingTempDirectory = recordings;
    storage::StorageUsageTracker tracker(options);
    const auto clearRecordings = tracker.requestClear(storage::StorageCacheKind::RecordingTemp);
    tracker.drain();
    require(clearRecordings.get().success && QFile::exists(nativeRecording),
            "clearing Store recording cache must preserve standalone files");
    require(qunsetenv("LOCALAPPDATA"), "Store cache LOCALAPPDATA fixture must be unset");
    require(storage::StorageUsageTracker::defaultRecordingTempDirectory().isEmpty(),
            "unavailable Store cache roots must not fall back to shared directories");
    require(qputenv("LOCALAPPDATA", "relative-store-data"),
            "relative Store cache LOCALAPPDATA fixture must be set");
    require(storage::StorageUsageTracker::defaultRecordingTempDirectory().isEmpty(),
            "relative Store cache roots must not create working-directory caches");
}

void refreshRequestsAreCoalesced() {
    TrackerDirs dirs;
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("config.json")), 10);
    UsageRecorder recorder;
    storage::StorageUsageTracker tracker(trackerOptions(dirs, recorder.callbacks()));
    tracker.requestRefresh();
    tracker.drain();
    require(tracker.usage().otherBytes == 10, "the initial refresh must observe the config file");

    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("extra.bin")), 20);
    for (int index = 0; index < 5; ++index) {
        tracker.requestRefresh();
    }
    tracker.drain();
    require(tracker.usage().otherBytes == 30, "coalesced refreshes must observe new files");

    std::lock_guard<std::mutex> lock(recorder.mutex);
    const int scans = static_cast<int>(recorder.usages.size());
    require(scans >= 4 && scans <= 6,
            "burst refreshes must coalesce into a single rescan of the changed state");
}

void staleRefreshReusesRecentScan() {
    TrackerDirs dirs;
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("config.json")), 10);
    UsageRecorder recorder;
    storage::StorageUsageTracker tracker(trackerOptions(dirs, recorder.callbacks()));
    tracker.requestRefresh();
    tracker.drain();
    std::size_t scansAfterFirst = 0;
    {
        std::lock_guard<std::mutex> lock(recorder.mutex);
        scansAfterFirst = recorder.usages.size();
        require(scansAfterFirst >= 2, "the first refresh must publish scanning and final usage");
    }

    // A completed scan is authoritative inside the staleness window, even when
    // files changed on disk in the meantime.
    writeBytes(QDir(dirs.appData).filePath(QStringLiteral("extra.bin")), 20);
    tracker.requestRefreshIfStale(std::chrono::hours(1));
    tracker.drain();
    {
        std::lock_guard<std::mutex> lock(recorder.mutex);
        require(recorder.usages.size() == scansAfterFirst,
                "a refresh inside the staleness window must reuse the cached snapshot");
    }
    require(tracker.usage().otherBytes == 10,
            "a skipped refresh must leave the cached usage untouched");

    // A zero window and an explicit request must both rescan.
    tracker.requestRefreshIfStale(std::chrono::milliseconds(0));
    tracker.drain();
    require(tracker.usage().otherBytes == 30, "a zero staleness window must force a rescan");
    tracker.requestRefresh();
    tracker.drain();
    require(tracker.usage().otherBytes == 30, "requestRefresh must bypass the staleness window");
}

void recordingTempClearHonorsActiveCutoff() {
    TrackerDirs dirs;
    const QDateTime cutoff = QDateTime::currentDateTime();
    const QString stale = QDir(dirs.recordingTemp).filePath(QStringLiteral("stale.pcm"));
    const QString staleDirectory =
        QDir(dirs.recordingTemp).filePath(QStringLiteral("stale-bundle"));
    const QString active = QDir(dirs.recordingTemp).filePath(QStringLiteral("active.pcm"));
    writeBytes(stale, 10);
    writeBytes(QDir(staleDirectory).filePath(QStringLiteral("bundle.bin")), 20);
    writeBytes(active, 40);
    setLastModified(stale, cutoff.addSecs(-3600));
    setLastModified(staleDirectory, cutoff.addSecs(-3600));
    setLastModified(active, cutoff.addSecs(3600));

    UsageRecorder recorder;
    storage::StorageUsageTracker tracker(trackerOptions(dirs, recorder.callbacks(), cutoff));
    tracker.requestRefresh();
    tracker.drain();
    require(tracker.usage().recordingTempBytes == 70,
            "recording temp bytes must include stale and active files");

    const auto result = tracker.requestClear(storage::StorageCacheKind::RecordingTemp);
    tracker.drain();
    require(result.valid() && result.get().success, "recording temp clear must succeed");
    require(!QFile::exists(stale) && !QDir(staleDirectory).exists(),
            "recording temp clear must remove stale entries");
    require(QFile::exists(active), "recording temp clear must keep active-session files");
    require(tracker.usage().recordingTempBytes == 40,
            "usage must reflect only the active session after the clear");
}
void executableDirectoryScanSkipsBundledBinaries() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "failed to create executable scan directory");
    const QString root = temporary.path();
    writeBytes(QDir(root).filePath(QStringLiteral("snow_shot.exe")), 4096);
    writeBytes(QDir(root).filePath(QStringLiteral("helper.dll")), 1024);
    writeBytes(QDir(root).filePath(QStringLiteral("audios/shutter.mp3")), 512);
    writeBytes(QDir(root).filePath(QStringLiteral("__data_directory")), 1);
    writeBytes(QDir(root).filePath(QStringLiteral("config.json")), 128);
    writeBytes(QDir(root).filePath(QStringLiteral("pinned_windows_v2/index.json")), 64);

    storage::StorageUsageTrackerOptions options;
    options.appDataDirectory = root;
    options.executableDirectory = root;
    storage::StorageUsageTracker tracker(options);
    tracker.requestRefresh();
    tracker.drain();
    const auto usage = tracker.usage();
    require(usage.otherBytes == 128 && usage.pinnedWindowBytes == 64,
            "executable directory usage scan must exclude bundled binaries and runtime assets");
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SnowShotTests"));
    QCoreApplication::setApplicationName(QStringLiteral("storage-usage-tracker-tests"));
    defaultCachesFollowTheDistributionPolicy();
    emptyLocationsDoNotInspectOrClearTheWorkingDirectory();
    nestedCachesAreCountedOnce();
    if (application.arguments().contains(QStringLiteral("--distribution-paths-only")))
        return 0;
    scanCategorizesAppOwnedLocations();
    executableDirectoryScanSkipsBundledBinaries();
    legacyLogsOutsideConfiguredRootsAreNotScanned();
    constructionDefersScanningUntilRefresh();
    workerRestartsAfterGoingIdle();
    missingLocationsReportZeroUsage();
    refreshRequestsAreCoalesced();
    staleRefreshReusesRecentScan();
    recordingTempClearHonorsActiveCutoff();
    return 0;
}
