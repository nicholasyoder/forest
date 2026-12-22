// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARCONFIG_H
#define TASKBARCONFIG_H

#include <QSettings>
#include <QString>
#include <QStringList>

// QSettings("Forest", "Taskbar") keys and defaults, shared by every taskbar instance.
namespace taskbarconfig {

constexpr char path[] = "desktop/panel/taskbar"; // must match taskbar.json's "settings"

// One icon button per app, instead of a labelled one per window.
constexpr char grouped[] = "grouped";
constexpr bool grouped_default = false;

// Where pinned apps go once they're open.
constexpr char openpins[] = "openpins";
constexpr char openpins_inplace[] = "inplace";   // the pin becomes the app's button
constexpr char openpins_slide[] = "slide";       // same, but moves after the remaining pins
constexpr char openpins_separate[] = "separate"; // pins stay launchers; windows get their own buttons
constexpr const char *openpins_default = openpins_separate;

// Between separate pins and the windows.
constexpr char separator[] = "separator";
constexpr bool separator_default = true;

constexpr char showpreviews[] = "showpreviews";
constexpr bool showpreviews_default = true;

constexpr char previewsize[] = "previewsize"; // maximum width, px
constexpr int previewsize_default = 250;

// Windows on other workspaces.
constexpr char elsewhere[] = "elsewhere";
constexpr char elsewhere_hide[] = "hide";
constexpr char elsewhere_pins[] = "pins"; // only as a state of their pin, unless pins are separate
constexpr char elsewhere_show[] = "show"; // like any other window
constexpr const char *elsewhere_default = elsewhere_hide;

constexpr char maxbuttonsize[] = "maxbuttonsize"; // labelled buttons, px
constexpr int maxbuttonsize_default = 170;

// Desktop IDs for installed apps, absolute paths for other .desktop files.
inline QStringList readPins(QSettings &settings)
{
    QStringList pins;
    const int count = settings.beginReadArray(QStringLiteral("pins"));
    pins.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        const QString app = settings.value(QStringLiteral("app")).toString();
        if (!app.isEmpty())
            pins.append(app);
    }
    settings.endArray();
    pins.removeDuplicates();
    return pins;
}

inline void writePins(QSettings &settings, const QStringList &pins)
{
    settings.remove(QStringLiteral("pins"));
    settings.beginWriteArray(QStringLiteral("pins"), pins.size());
    for (int i = 0; i < pins.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("app"), pins.at(i));
    }
    settings.endArray();
}

} // namespace taskbarconfig

#endif // TASKBARCONFIG_H
