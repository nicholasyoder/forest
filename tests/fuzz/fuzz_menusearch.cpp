// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fuzz.h"
#include "panel/panel-plugins/mainmenu/calculator.h"
#include "panel/panel-plugins/mainmenu/searchmatch.h"

#include <QByteArrayView>

#include <cmath>

// Input: query, newline, app name.
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const QString input = QString::fromUtf8(QByteArrayView(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size)));
    const QString text = input.section(QLatin1Char('\n'), 0, 0);
    const QString name = input.section(QLatin1Char('\n'), 1);

    const searchmatch::Target target(name, name, {name}, name);
    for (const qsizetype start : target.name.starts)
        FOREST_FUZZ_CHECK(start >= 0 && start <= target.name.text.size());
    const searchmatch::Tier tier = searchmatch::match(target, searchmatch::Query(text));
    FOREST_FUZZ_CHECK(tier >= searchmatch::ExactName && tier <= searchmatch::NoMatch);

    if (const auto value = calculator::evaluate(text, QLatin1Char(','))) {
        FOREST_FUZZ_CHECK(std::isfinite(*value));
        FOREST_FUZZ_CHECK(!calculator::format(*value).isEmpty());
    }
    return 0;
}
