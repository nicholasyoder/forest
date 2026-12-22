// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fuzz.h"
#include "panel/panel-plugins/taskbar/recentfiles.h"

#include <QBuffer>

// Input: a recently-used.xbel.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    const QList<RecentFiles::Bookmark> bookmarks = RecentFiles::parse(&buffer);
    for (qsizetype i = 0; i < bookmarks.size(); ++i) {
        FOREST_FUZZ_CHECK(bookmarks.at(i).path.startsWith(QLatin1Char('/')));
        FOREST_FUZZ_CHECK(!bookmarks.at(i).apps.isEmpty());
        FOREST_FUZZ_CHECK(i == 0 || !(bookmarks.at(i).used > bookmarks.at(i - 1).used));
    }
    return 0;
}
