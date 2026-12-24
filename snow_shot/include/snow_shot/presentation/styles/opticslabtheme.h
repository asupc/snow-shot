#ifndef SNOW_SHOT_PRESENTATION_STYLES_OPTICSLABTHEME_H
#define SNOW_SHOT_PRESENTATION_STYLES_OPTICSLABTHEME_H

#include "snow_shot/presentation/styles/themecolorscheme.h"

#include <QColor>
#include <QFont>
#include <QStringList>

namespace snow_shot::presentation::styles {

// Shared tokens for the Optics Lab settings surface hierarchy:
// chassis (bg-0) < shell (bg-1) < plate (bg-2) < elevated hover/control (bg-3).
inline QColor opticsChassisColor(const ThemeColorScheme& scheme) {
    return scheme.appearance == ThemeAppearance::Dark ? QColor(QStringLiteral("#0B1018"))
                                                      : QColor(QStringLiteral("#E6EDF6"));
}

inline QColor opticsShellColor(const ThemeColorScheme& scheme) {
    return scheme.map.colorBgLayout;
}

inline QColor opticsPlateColor(const ThemeColorScheme& scheme) {
    return scheme.map.colorBgContainer;
}

inline QColor opticsControlSurfaceColor(const ThemeColorScheme& scheme) {
    return scheme.appearance == ThemeAppearance::Dark ? QColor(QStringLiteral("#111925"))
                                                      : QColor(QStringLiteral("#F3F7FB"));
}

inline QColor opticsElevatedColor(const ThemeColorScheme& scheme) {
    return scheme.appearance == ThemeAppearance::Dark ? QColor(QStringLiteral("#1D2A3B"))
                                                      : QColor(QStringLiteral("#E6EEF7"));
}

inline QColor opticsHairlineColor(const ThemeColorScheme& scheme) {
    return scheme.map.colorBorderSecondary;
}

inline QColor opticsTelemetryColor(const ThemeColorScheme& scheme) {
    return scheme.appearance == ThemeAppearance::Dark ? QColor(QStringLiteral("#67E8F9"))
                                                      : QColor(QStringLiteral("#0284C7"));
}

inline QColor opticsAlphaColor(const QColor& color, qreal alpha) {
    QColor result = color;
    result.setAlphaF(alpha);
    return result;
}

inline QColor opticsBlendColor(const QColor& foreground, const QColor& background, qreal alpha) {
    const qreal a = qBound<qreal>(0.0, alpha, 1.0);
    return QColor::fromRgbF(
        foreground.redF() * a + background.redF() * (1.0 - a),
        foreground.greenF() * a + background.greenF() * (1.0 - a),
        foreground.blueF() * a + background.blueF() * (1.0 - a));
}

inline QFont opticsMonoFont(int pixelSize, bool semibold = false) {
    QFont font;
    font.setFamilies({QStringLiteral("JetBrains Mono"), QStringLiteral("Cascadia Mono"),
                      QStringLiteral("Consolas")});
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(pixelSize);
    font.setWeight(semibold ? QFont::DemiBold : QFont::Normal);
    return font;
}

} // namespace snow_shot::presentation::styles

#endif // SNOW_SHOT_PRESENTATION_STYLES_OPTICSLABTHEME_H
