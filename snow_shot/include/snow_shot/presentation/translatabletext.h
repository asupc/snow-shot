#ifndef SNOW_SHOT_PRESENTATION_TRANSLATABLETEXT_H
#define SNOW_SHOT_PRESENTATION_TRANSLATABLETEXT_H

#include <QString>

namespace snow_shot::presentation::settings {

struct TranslatableText {
    const char* source = nullptr;

    [[nodiscard]] constexpr bool isValid() const {
        return source != nullptr && *source != '\0';
    }

    [[nodiscard]] QString translated() const {
        return isValid() ? QString::fromUtf8(source) : QString();
    }
};

} // namespace snow_shot::presentation::settings

#endif // SNOW_SHOT_PRESENTATION_TRANSLATABLETEXT_H
