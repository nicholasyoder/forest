// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fuzz.h"
#include "library/hotkeyconfig/hotkeyconfig.h"

#include <QString>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const QString raw = QString::fromUtf8(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));

    // Fuzz parseDBusAction / formatDBusAction round-trip invariants.
    const auto parsed = hotkeyconfig::parseDBusAction(raw);
    if (parsed.has_value()) {
        const QString formatted = hotkeyconfig::formatDBusAction(*parsed);
        FOREST_FUZZ_CHECK(formatted.startsWith(QLatin1String("DBUS:")));
        const auto reparsed = hotkeyconfig::parseDBusAction(formatted);
        FOREST_FUZZ_CHECK(reparsed.has_value());
        FOREST_FUZZ_CHECK(reparsed->systemBus == parsed->systemBus);
        // Fields without ',' round-trip cleanly through comma-separated formatting.
        const bool clean = !parsed->service.contains(',') && !parsed->path.contains(',')
            && !parsed->interface.contains(',') && !parsed->method.contains(',')
            && !parsed->arg.contains(',');
        if (clean) {
            FOREST_FUZZ_CHECK(reparsed->service == parsed->service);
            FOREST_FUZZ_CHECK(reparsed->path == parsed->path);
            FOREST_FUZZ_CHECK(reparsed->interface == parsed->interface);
            FOREST_FUZZ_CHECK(reparsed->method == parsed->method);
            FOREST_FUZZ_CHECK(reparsed->arg == parsed->arg);
            FOREST_FUZZ_CHECK(reparsed->sameTarget(*parsed));
        }
        (void)hotkeyconfig::takesActivationToken(*parsed);
    }

    // Also exercise trigger parsers on arbitrary input.
    const auto trig = hotkeyconfig::parseTrigger(raw);
    if (trig.has_value()) {
        (void)hotkeyconfig::triggerMatches(*trig, trig->modifiers, trig->keysym);
    }
    (void)hotkeyconfig::triggerDisplay(raw);
    (void)hotkeyconfig::triggerRefusal(raw);
    (void)hotkeyconfig::triggerFromLegacy(raw);

    return 0;
}
