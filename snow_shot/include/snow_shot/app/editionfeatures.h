#ifndef SNOW_SHOT_APP_EDITIONFEATURES_H
#define SNOW_SHOT_APP_EDITIONFEATURES_H

#include "snow_shot/app/edition.h"

#include <QString>

namespace snow_shot::app {
[[nodiscard]] inline bool editionActionToolAvailable(const QString& id) {
    if (id == QStringLiteral("airdrop")) {
#ifdef Q_OS_MACOS
        return true;
#else
        return false;
#endif
    }
    if (id == QStringLiteral("barcode-recognition"))
        return edition::qrRecognition;
    return true;
}

[[nodiscard]] inline bool editionConfigurationKeyAvailable(const QString& key) {
    if (!edition::qrRecognition && (key == QStringLiteral("screenshot/auto_recognize_qr_code") ||
                                    key.endsWith(QStringLiteral("/qr_code_recognition"))))
        return false;
    return true;
}
} // namespace snow_shot::app

#endif // SNOW_SHOT_APP_EDITIONFEATURES_H
