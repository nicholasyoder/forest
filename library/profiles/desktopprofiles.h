// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DESKTOPPROFILES_H
#define DESKTOPPROFILES_H

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <limits>
#include <optional>

namespace desktopprofiles {

inline constexpr char kPreviousProfileId[] = "previous";

struct Paths {
    QString systemProfilesDir;
    QString userProfilesDir;
    QString configDir;
    QString themesDir;
    QString appletDir;
    QString currentVersion;

    static Paths standard();
};

struct ProfileInfo {
    QString id;
    QString name;
    QString description;
    QString version;
    QString dirPath;
    int order = std::numeric_limits<int>::max();
    bool builtin = false;
    bool isPrevious = false;
    bool isSnapshot = false;
    bool includesPanels = false;
    bool includesTheme = false;
    bool includesAccent = false;
    bool includesIconTheme = false;
    bool includesUiSize = false;
    bool includesFonts = false;
    bool includesWallpaper = false;
    QString theme;
    int panelCount = 0;
};

struct SaveOptions {
    QString name;
    QString description;
    bool includePanels = true;
    bool includeTheme = true;
    bool includeAccent = true;
    bool includeIconTheme = true;
    bool includeUiSize = true;
    bool includeFonts = false;
    bool includeWallpaper = false;
    bool isPrevious = false;
    QString previousActiveId; // recorded on "previous" so Undo restores active profile state
};

struct ApplyResult {
    bool ok = false;
    QString error;
    QStringList warnings;
    QStringList missingApplets;
    QString missingTheme;

    bool panelsChanged = false;
    QStringList keptAppletIds;       // call reloadapplet(id) after panel.reload
    QStringList unusedInstanceFiles; // delete after panel.reload returns
    bool themeOrScaleChanged = false;
    bool iconThemeChanged = false;
    bool fontsChanged = false;
    bool wallpaperChanged = false;
    QString appliedId;
    QString appliedName;
};

bool isValidProfileId(const QString &id);

QList<ProfileInfo> list(const Paths &paths = Paths::standard());
std::optional<ProfileInfo> find(const QString &id, const Paths &paths = Paths::standard());

QString activeProfileId(const Paths &paths = Paths::standard());
void setActiveProfileId(const QString &id, const Paths &paths = Paths::standard());

QString generateId(const QString &name, const Paths &paths = Paths::standard());

bool saveCurrent(const QString &id, const SaveOptions &opts, QString *error = nullptr,
                 const Paths &paths = Paths::standard());
bool updateProfile(const QString &id, QString *error = nullptr,
                   const Paths &paths = Paths::standard());
bool renameProfile(const QString &id, const QString &newName, const QString &newDescription,
                   QString *error = nullptr, const Paths &paths = Paths::standard());
bool deleteProfile(const QString &id, QString *error = nullptr,
                   const Paths &paths = Paths::standard());

// True when the live config differs from the profile's governed settings.
bool isModified(const QString &id, const Paths &paths = Paths::standard());

// Stages, upgrades, validates, and writes config files (with Panel.conf last).
// Caller invokes executeReload() to reload live processes and remove unused instance files.
ApplyResult applyFiles(const QString &id, bool savePrevious = true,
                       const Paths &paths = Paths::standard());

// Reloads panels, kept applets, stylesheet/Biome/toolkits, and deletes unused instance files.
void executeReload(const ApplyResult &result, QObject *context = nullptr,
                   std::function<void()> onFinished = {});

} // namespace desktopprofiles

#endif // DESKTOPPROFILES_H
