// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringView>

namespace snow_shot::shortcuts {
inline bool localShortcutKeysMayConflict(QStringView first, QStringView second) {
    const auto firstSplit = first.indexOf(u'/');
    const auto secondSplit = second.indexOf(u'/');
    if (firstSplit < 0 || secondSplit < 0)
        return false;
    return first.first(firstSplit) == second.first(secondSplit);
}
} // namespace snow_shot::shortcuts
