#include "recordingexportprofile.h"
#include "screenrecordinggeometry.h"
#include "snow_shot/presentation/recordinginputs.h"
#include "snow_shot/storage/settingsadapters.h"

namespace snow_shot::presentation::recording {
namespace {

constexpr int kRecordingFrameRate = 24;
constexpr int kAnimatedImageFrameRate = 10;
constexpr auto kRecordingMaximumSize = QSize(1920, 1080);
constexpr auto kAnimatedImageMaximumSize = QSize(1280, 720);

} // namespace

RecordingExportProfile RecordingExportProfile::resolve(const QString& outputFormat,
                                                       const QSize& captureSize,
                                                       std::optional<bool> loopAnimatedImages) {
    const storage::RecordingSettings settings;
    RecordingExportProfile result;
    const auto media = recordingMedia(outputFormat);
    result.audioBitrateKbps = 160;
    if (media == RecordingMedia::AudioOnly) {
        result.format = SNOW_RECORDING_OUTPUT_FORMAT_M4A;
        result.extension = QStringLiteral("m4a");
        return result;
    }
    result.loopAnimatedImages = loopAnimatedImages.value_or(settings.loopAnimatedImages());
    auto& video = result.video.emplace();
    video.codec = SNOW_CAPTURE_VIDEO_CODEC_H264;
    video.preset = SNOW_CAPTURE_VIDEO_ENCODING_PRESET_VERYFAST;
    video.quality = 80;
    video.useHardwareEncoder = false;
    video.captureFps = kRecordingFrameRate;
    const bool mp4 = media == RecordingMedia::VideoWithAudio;
    video.maximumSize = screenRecordingOrientedMaximumSize(
        mp4 ? kRecordingMaximumSize : kAnimatedImageMaximumSize, captureSize);
    video.targetFps = mp4 ? kRecordingFrameRate : kAnimatedImageFrameRate;
    if (mp4)
        return result;
    if (outputFormat == QStringLiteral("apng")) {
        result.format = SNOW_RECORDING_OUTPUT_FORMAT_APNG;
        result.extension = QStringLiteral("apng");
    } else if (outputFormat == QStringLiteral("webp")) {
        result.format = SNOW_RECORDING_OUTPUT_FORMAT_WEBP;
        result.extension = QStringLiteral("webp");
    } else {
        result.format = SNOW_RECORDING_OUTPUT_FORMAT_GIF;
        result.extension = QStringLiteral("gif");
    }
    return result;
}

SnowRecordingClipOptions RecordingExportProfile::clipOptions() const {
    SnowRecordingClipOptions options{};
    options.version = 1;
    options.struct_size = sizeof(options);
    options.format = format;
    if (video) {
        options.codec = video->codec;
        options.preset = video->preset;
        options.quality = video->quality;
        options.fps = video->targetFps;
        options.hardware = video->useHardwareEncoder;
        options.loop = loopAnimatedImages;
    }
    return options;
}

void RecordingPlaybackSettings::applyTo(SnowRecordingClipExportOptions& options) const {
    if (options.target.version && options.target.format == SNOW_RECORDING_OUTPUT_FORMAT_M4A)
        return;
    options.playback.overlay = overlay;
    options.playback.progress_bar_rgba = barColor;
    options.playback.progress_bar_size = barSize;
    if (font)
        font->applyTo(options.playback);
}

SnowRecordingClipOptions RecordingExportProfile::captureOptions(bool postProcessing) const {
    auto options = clipOptions();
    if (postProcessing && video) {
        options.format = SNOW_RECORDING_OUTPUT_FORMAT_MP4;
        options.quality = snow_recording_reencode_source_quality(options.quality);
    }
    return options;
}

SnowRecordingClipExportOptions RecordingExportProfile::exportOptions() const {
    SnowRecordingClipExportOptions options{};
    options.version = SNOW_RECORDING_CLIP_EXPORT_OPTIONS_VERSION;
    options.struct_size = sizeof(options);
    options.speed_percent = 100;
    options.volume_percent = 100;
    options.target = clipOptions();
    if (video) {
        options.maximum_width = static_cast<uint32_t>(video->maximumSize.width());
        options.maximum_height = static_cast<uint32_t>(video->maximumSize.height());
    }
    options.audio_bitrate_kbps = audioBitrateKbps;
    options.export_preset = exportPreset;
    return options;
}

} // namespace snow_shot::presentation::recording
