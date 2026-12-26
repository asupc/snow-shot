#pragma once

#include <QCoreApplication>
#include <QStringView>
#include <array>

namespace snow_shot::presentation {

inline constexpr QStringView chooseRecordingFormatAtExport{u"choose_at_export"};
struct RecordingFormatOption {
    QStringView id;
    const char* label;
};
inline constexpr std::array<RecordingFormatOption, 5> recordingExportFormats{{
    {u"mp4", "MP4"},
    {u"gif", "GIF"},
    {u"apng", "APNG"},
    {u"webp", "WebP"},
    {u"m4a", "M4A"},
}};

inline QString recordingFormatLabel(QStringView format) {
    const char* label = "导出时选择";
    if (format != chooseRecordingFormatAtExport) {
        label = recordingExportFormats.front().label;
        for (const auto& option : recordingExportFormats) {
            if (format == option.id)
                label = option.label;
        }
    }
    return QString::fromUtf8(label);
}

enum class RecordingMedia { VideoWithAudio, AudioOnly, Animation };

inline RecordingMedia recordingMedia(QStringView format) {
    if (format == u"m4a")
        return RecordingMedia::AudioOnly;
    if (format == u"mp4" || format == chooseRecordingFormatAtExport)
        return RecordingMedia::VideoWithAudio;
    return RecordingMedia::Animation;
}

struct RecordingInputs {
    RecordingMedia media;
    bool microphone;
    bool systemAudio;

    static RecordingInputs resolve(QStringView format, bool microphoneEnabled, bool systemEnabled) {
        const auto media = recordingMedia(format);
        const bool audio = media != RecordingMedia::Animation;
        return {media, audio && microphoneEnabled, audio && systemEnabled};
    }

    bool capturesScreen() const {
        return media != RecordingMedia::AudioOnly;
    }
    bool needsScreenPermission() const {
        return capturesScreen() || systemAudio;
    }
};

} // namespace snow_shot::presentation
