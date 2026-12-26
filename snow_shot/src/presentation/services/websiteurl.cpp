#include "snow_shot/presentation/websiteurl.h"

namespace snow_shot::presentation {

QUrl localizedWebsiteUrl(const QUrl& address) {
    const QUrl website(QStringLiteral(SNOW_SHOT_WEBSITE_URL));
    QUrl url = address.isRelative() ? website.resolved(address) : address;
    if (!url.isValid() ||
        (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http")) ||
        (url.host() != website.host() && url.host() != QStringLiteral("snowshot.top"))) {
        return url;
    }

    QString path = url.path(QUrl::FullyEncoded);
    if (path == QStringLiteral("/zh") || path.startsWith(QStringLiteral("/zh/"))) {
        return url;
    }

    path.prepend(path.isEmpty() ? QStringLiteral("/zh/") : QStringLiteral("/zh"));
    url.setPath(path, QUrl::StrictMode);
    return url;
}

} // namespace snow_shot::presentation
