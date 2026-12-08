// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fuzz.h"
#include "system/system-settings/xcursorparse.h"

#include <QByteArrayView>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const QByteArrayView view(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    const QList<int> sizes = xcursor::parseNominalSizes(view);

    // Invariants: strictly increasing, positive, bounded.
    int prev = 0;
    for (int s : sizes) {
        FOREST_FUZZ_CHECK(s >= 1 && s <= 512);
        FOREST_FUZZ_CHECK(s > prev);
        prev = s;
    }

    if (!sizes.isEmpty()) {
        const int snapped = xcursor::snapSize(24, sizes);
        FOREST_FUZZ_CHECK(sizes.contains(snapped));
        const int steppedUp = xcursor::stepSize(snapped, 1, sizes);
        const int steppedDown = xcursor::stepSize(snapped, -1, sizes);
        FOREST_FUZZ_CHECK(sizes.contains(steppedUp) && sizes.contains(steppedDown));
        FOREST_FUZZ_CHECK(steppedUp >= snapped && steppedDown <= snapped);
    }

    return 0;
}
