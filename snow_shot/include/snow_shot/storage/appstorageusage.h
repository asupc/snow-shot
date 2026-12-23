#ifndef SNOW_SHOT_STORAGE_APPSTORAGEUSAGE_H
#define SNOW_SHOT_STORAGE_APPSTORAGEUSAGE_H

#include <QMetaType>
#include <QString>

namespace snow_shot::storage {

enum class StorageCacheKind {
    RecordingTemp,
};

// App-wide on-disk usage snapshot covering every location the app owns: the
// app data directory (pinned windows, OCR assets, remaining files) plus the
// recording-temp cache directory.
struct AppStorageUsage {
    qint64 pinnedWindowBytes = 0;
    qint64 ocrAssetBytes = 0;
    qint64 recordingTempBytes = 0;
    qint64 otherBytes = 0;
    qint64 diagnosticsBytes = 0;
    bool scanning = false;

    [[nodiscard]] qint64 totalBytes() const {
        return pinnedWindowBytes + ocrAssetBytes + recordingTempBytes + otherBytes +
               diagnosticsBytes;
    }

    friend bool operator==(const AppStorageUsage& first, const AppStorageUsage& second) {
        return first.pinnedWindowBytes == second.pinnedWindowBytes &&
               first.ocrAssetBytes == second.ocrAssetBytes &&
               first.recordingTempBytes == second.recordingTempBytes &&
               first.otherBytes == second.otherBytes &&
               first.diagnosticsBytes == second.diagnosticsBytes &&
               first.scanning == second.scanning;
    }
};

} // namespace snow_shot::storage

Q_DECLARE_METATYPE(snow_shot::storage::AppStorageUsage)

#endif // SNOW_SHOT_STORAGE_APPSTORAGEUSAGE_H
