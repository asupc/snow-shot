#ifndef SNOW_SHOT_PRESENTATION_RECORDINGAUTOMATIONOPTIONS_H
#define SNOW_SHOT_PRESENTATION_RECORDINGAUTOMATIONOPTIONS_H

#include <QJsonArray>
#include <QJsonObject>

namespace snow_shot::presentation {
inline const QJsonObject& recordingAutomationOptionContracts() {
    // clang-format off
    static const QJsonObject contracts{
        {QStringLiteral("path"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("format"), QStringLiteral("output-path")}}},
        {QStringLiteral("format"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("enum"), QJsonArray{
                 QStringLiteral("mp4"),
                 QStringLiteral("m4a"),
                 QStringLiteral("gif"),
                 QStringLiteral("apng"),
                 QStringLiteral("webp")}}}},
        {QStringLiteral("start_delay_seconds"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), 0},
             {QStringLiteral("maximum"), 10}}},
        {QStringLiteral("microphone"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("system_audio"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("microphone_gain_db"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), -24},
             {QStringLiteral("maximum"), 24}}},
        {QStringLiteral("system_audio_gain_db"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), -24},
             {QStringLiteral("maximum"), 24}}},
        {QStringLiteral("loop"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("capture_toolbar"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("follow_mouse"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("show_cursor"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("show_keyboard"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("record_number_keys"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("record_letters_and_symbols"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("record_control_keys"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("preserve_keyboard_shortcuts"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("webcam"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("webcam_size"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), 50},
             {QStringLiteral("maximum"), 500}}},
        {QStringLiteral("webcam_frame_rate"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), 1},
             {QStringLiteral("maximum"), 30}}},
        {QStringLiteral("webcam_shape"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("enum"), QJsonArray{
                 QStringLiteral("square"),
                 QStringLiteral("circle")}}}},
        {QStringLiteral("mouse_highlight"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("record_mouse_clicks"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("record_mouse_scrolling"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("mouse_trail_duration_ms"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), 100},
             {QStringLiteral("maximum"), 2000}}},
        {QStringLiteral("keyboard_size"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), 32},
             {QStringLiteral("maximum"), 128}}},
        {QStringLiteral("keyboard_background"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("format"), QStringLiteral("qt-color")}}},
        {QStringLiteral("keyboard_foreground"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("format"), QStringLiteral("qt-color")}}},
        {QStringLiteral("mouse_trail"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("format"), QStringLiteral("qt-color")}}},
        {QStringLiteral("mouse_click"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("format"), QStringLiteral("qt-color")}}},
        {QStringLiteral("mouse_highlight_color"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("format"), QStringLiteral("qt-color")}}},
        {QStringLiteral("mouse_highlight_radius"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), 8},
             {QStringLiteral("maximum"), 128}}},
        {QStringLiteral("post_processing"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("boolean")}}},
        {QStringLiteral("post_processing_effect"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("enum"), QJsonArray{
                 QStringLiteral("progress_bar"),
                 QStringLiteral("playback_time")}}}},
        {QStringLiteral("progress_bar_size"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("integer")},
             {QStringLiteral("minimum"), 3},
             {QStringLiteral("maximum"), 32}}},
        {QStringLiteral("progress_bar_color"),
         QJsonObject{
             {QStringLiteral("type"), QStringLiteral("string")},
             {QStringLiteral("format"), QStringLiteral("qt-color")}}},
    };
    // clang-format on
    return contracts;
}
} // namespace snow_shot::presentation

#endif // SNOW_SHOT_PRESENTATION_RECORDINGAUTOMATIONOPTIONS_H
