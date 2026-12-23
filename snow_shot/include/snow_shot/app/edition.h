#ifndef SNOW_SHOT_APP_EDITION_H
#define SNOW_SHOT_APP_EDITION_H

#include <QCoreApplication>
#include <QString>

#ifndef SNOW_SHOT_EDITION_MINI
#define SNOW_SHOT_EDITION_MINI 0
#endif
#ifndef SNOW_SHOT_ENABLE_QR_RECOGNITION
#define SNOW_SHOT_ENABLE_QR_RECOGNITION (!SNOW_SHOT_EDITION_MINI)
#endif

namespace snow_shot::app::edition {
inline constexpr bool isMini = SNOW_SHOT_EDITION_MINI != 0;
inline constexpr bool qrRecognition = SNOW_SHOT_ENABLE_QR_RECOGNITION != 0;

[[nodiscard]] inline QString productName() {
    return isMini ? QCoreApplication::translate("EditionMetadata", "Snow Shot Mini")
                  : QCoreApplication::translate("EditionMetadata", "Snow Shot");
}
[[nodiscard]] inline QString applicationName() {
    return isMini ? QStringLiteral("snow_shot_mini") : QStringLiteral("snow_shot");
}
[[nodiscard]] inline QString registryName() {
    return isMini ? QStringLiteral("SnowShotMini") : QStringLiteral("SnowShot");
}
[[nodiscard]] inline QString executableName() {
    return applicationName();
}
[[nodiscard]] inline QString productId() {
    return isMini ? QStringLiteral("snow-shot-mini") : QStringLiteral("snow-shot");
}
[[nodiscard]] inline QString portableMarkerName() {
    return isMini ? QStringLiteral("__mini_data_directory") : QStringLiteral("__data_directory");
}
[[nodiscard]] inline QString updaterName() {
    return productId() + QStringLiteral("-updater");
}
[[nodiscard]] inline QString bundleId() {
    return QStringLiteral("com.snowshot.") + applicationName();
}
} // namespace snow_shot::app::edition

#endif
