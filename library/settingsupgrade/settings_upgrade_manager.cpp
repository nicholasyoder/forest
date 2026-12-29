// SPDX-License-Identifier: LGPL-3.0-or-later

#include "settings_upgrade_manager.h"

#include "appindex.h"
#include "appusage.h"
#include "forestbus.h"
#include "hotkeyconfig.h"
#include "panelconfig.h"
#include "taskbarconfig.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <functional>

namespace {

// Next free "<prefix>NNNN" key in group, or "" if some entry already has key == value.
QString next_free_key(QSettings *settings, const QString &group, const QString &prefix,
                      const QString &key, const QString &value){
    settings->beginGroup(group);
    int last = -1;
    bool exists = false;
    foreach (QString child, settings->childGroups()){
        if (settings->value(child + "/" + key).toString() == value) exists = true;
        if (child.startsWith(prefix)) last = qMax(last, child.mid(prefix.length()).toInt());
    }
    settings->endGroup();
    if (exists) return "";
    return group + "/" + prefix + QString("%1").arg(last + 1, 4, 10, QChar('0'));
}

QVector<int> parse_version(const QString &version){
    QVector<int> parts;
    for (const QString &part : version.split(QLatin1Char('.')))
        parts.append(part.toInt());
    return parts;
}

void migrate_group_list_to_array(QSettings &settings, const QString &group){
    if (settings.contains(group + QStringLiteral("/size")))
        return;

    settings.beginGroup(group);
    const QStringList children = settings.childGroups();
    if (children.isEmpty()) {
        settings.endGroup();
        return;
    }

    QList<QVariantMap> records;
    records.reserve(children.size());
    for (const QString &child : children) {
        settings.beginGroup(child);
        QVariantMap record;
        for (const QString &key : settings.childKeys())
            record.insert(key, settings.value(key));
        records.append(std::move(record));
        settings.endGroup();
    }
    settings.endGroup();

    settings.remove(group);
    settings.beginWriteArray(group, records.size());
    for (int i = 0; i < records.size(); ++i) {
        settings.setArrayIndex(i);
        const QVariantMap &record = records.at(i);
        for (auto it = record.cbegin(); it != record.cend(); ++it)
            settings.setValue(it.key(), it.value());
    }
    settings.endArray();
}

// Panel.conf's flat `plugins` array, from earlier 0.16.0 development versions.
QList<panelconfig::PluginEntry> read_flat_plugins(QSettings &settings){
    QList<panelconfig::PluginEntry> entries;
    QSet<QString> used_ids;
    const int count = settings.beginReadArray(QStringLiteral("plugins"));
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        const QString name = settings.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty())
            continue;
        QString id = settings.value(QStringLiteral("id")).toString().trimmed();
        if (!panelconfig::isValidAppletName(id) || used_ids.contains(id))
            id = panelconfig::makeInstanceId(name, used_ids);
        used_ids.insert(id);
        entries.append({name, id});
    }
    settings.endArray();
    return entries;
}

void write_flat_plugins(QSettings &settings, const QList<panelconfig::PluginEntry> &entries){
    settings.remove(QStringLiteral("plugins"));
    settings.beginWriteArray(QStringLiteral("plugins"), entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("name"), entries.at(i).name);
        settings.setValue(QStringLiteral("id"), entries.at(i).id);
    }
    settings.endArray();
}

void migrate_panel_plugins_to_names(QSettings &panel_settings){
    const int count = panel_settings.beginReadArray(QStringLiteral("plugins"));
    bool hasLegacyPath = false;
    for (int i = 0; i < count; ++i) {
        panel_settings.setArrayIndex(i);
        if (panel_settings.contains(QStringLiteral("path"))) {
            hasLegacyPath = true;
            break;
        }
    }
    if (!hasLegacyPath) {
        panel_settings.endArray();
        return;
    }

    QList<panelconfig::PluginEntry> entries;
    QSet<QString> usedIds;
    for (int i = 0; i < count; ++i) {
        panel_settings.setArrayIndex(i);
        if (panel_settings.contains(QStringLiteral("path"))) {
            if (!panel_settings.value(QStringLiteral("enabled"), false).toBool())
                continue;
            const QString name = panelconfig::appletNameFromLegacyPath(
                panel_settings.value(QStringLiteral("path")).toString());
            if (name.isEmpty())
                continue;
            const QString id = panelconfig::makeInstanceId(name, usedIds);
            usedIds.insert(id);
            entries.append({name, id});
        } else {
            const QString name = panel_settings.value(QStringLiteral("name")).toString().trimmed();
            if (name.isEmpty())
                continue;
            QString id = panel_settings.value(QStringLiteral("id")).toString().trimmed();
            if (id.isEmpty() || usedIds.contains(id))
                id = panelconfig::makeInstanceId(name, usedIds);
            usedIds.insert(id);
            entries.append({name, id});
        }
    }
    panel_settings.endArray();

    write_flat_plugins(panel_settings, entries);
    panel_settings.sync();
}

// The main menu's launch counts, by localized app name, become usage scores by desktop ID.
void migrate_menu_hit_counts(const QString &menuFile){
    if (!QFile::exists(menuFile))
        return;
    QSettings menu_settings(menuFile, QSettings::IniFormat);
    menu_settings.beginGroup(QStringLiteral("hitCounts"));
    const QStringList names = menu_settings.allKeys();
    if (names.isEmpty())
        return;

    QHash<QString, QString> ids{{QStringLiteral("Power"), QStringLiteral("power-manager.desktop")}};
    AppIndex index;
    for (const AppEntry &app : index.apps()) {
        if (app.visible && !ids.contains(app.name))
            ids.insert(app.name, app.id);
    }
    AppUsage usage;
    for (const QString &name : names) {
        const QString id = ids.value(name);
        if (!id.isEmpty() && !usage.contains(id))
            usage.setScore(id, menu_settings.value(name).toInt());
    }
    if (usage.flush())
        menu_settings.remove(QString());
}

// The taskbar applet took over from windowlist. Any quicklaunch stays, with its launchers.
void replace_windowlist_with_taskbar(QSettings &panel_settings, const QString &configDir){
    const QString old_name = QStringLiteral("windowlist");
    const QString new_name = QStringLiteral("taskbar");
    bool has_windowlist = false;
    bool has_taskbar = false;
    QSet<QString> used_ids;
    const QList<panelconfig::PluginEntry> entries = read_flat_plugins(panel_settings);
    for (const panelconfig::PluginEntry &entry : entries) {
        has_windowlist |= entry.name == old_name;
        has_taskbar |= entry.name == new_name;
        used_ids.insert(entry.id);
    }
    if (!has_windowlist)
        return;

    // A taskbar that's already there keeps its place and settings.
    const QString oldFile = QDir(configDir).filePath(QStringLiteral("Window List.conf"));
    if (!has_taskbar && QFile::exists(oldFile)) {
        const QSettings old_settings(oldFile, QSettings::IniFormat);
        QSettings taskbar_settings(QDir(configDir).filePath(QStringLiteral("Taskbar.conf")), QSettings::IniFormat);
        const std::pair<const char *, const char *> keys[] = {
            {"showthumbnails", taskbarconfig::showpreviews},
            {"previewsize", taskbarconfig::previewsize},
            {"maxbuttonsize", taskbarconfig::maxbuttonsize},
        };
        for (const auto &[old_key, new_key] : keys) {
            if (old_settings.contains(old_key) && !taskbar_settings.contains(new_key))
                taskbar_settings.setValue(new_key, old_settings.value(old_key));
        }
    }

    QList<panelconfig::PluginEntry> updated;
    for (const panelconfig::PluginEntry &entry : entries) {
        if (entry.name != old_name) {
            updated.append(entry);
        } else if (!has_taskbar) {
            updated.append({new_name, panelconfig::makeInstanceId(new_name, used_ids)});
            has_taskbar = true;
        }
    }
    write_flat_plugins(panel_settings, updated);
}

// The flat settings and `plugins` become the group of a first panel, and applets that can be
// added several times get a settings file per instance instead of one per type.
void migrate_to_panel_groups(QSettings &panel_settings, const QString &configDir){
    if (!panel_settings.contains(QStringLiteral("plugins/size")))
        return;

    // Applet -> its old settings file.
    const QHash<QString, QString> multiple = {
        {"clock", "Clock"}, {"cpumonitor", "CPU Monitor"}, {"memorymonitor", "Memory Monitor"},
        {"gpumonitor", "GPU Monitor"}, {"vrammonitor", "VRAM Monitor"}, {"sensors", "Temperature Monitor"},
        {"quicklaunch", "Quicklaunch"}, {"deskswitch", {}}, {"separator", {}},
    };

    const QDir dir(configDir);
    QList<panelconfig::PluginEntry> applets;
    QSet<QString> seen;
    QSet<QString> old_files;
    for (const panelconfig::PluginEntry &entry : read_flat_plugins(panel_settings)) {
        if (seen.contains(entry.name) && !multiple.contains(entry.name))
            continue;
        seen.insert(entry.name);
        applets.append(entry);

        const QString old_name = multiple.value(entry.name);
        const QString old_file = old_name.isEmpty() ? QString() : dir.filePath(old_name + QStringLiteral(".conf"));
        if (!QFile::exists(old_file))
            continue;
        const QString new_file = dir.filePath(QStringLiteral("panel/") + entry.id + QStringLiteral(".conf"));
        QDir().mkpath(QFileInfo(new_file).absolutePath());
        QFile::remove(new_file);
        if (!QFile::copy(old_file, new_file)) {
            qWarning() << "Failed to copy" << old_file << "to" << new_file;
            return;
        }
        old_files.insert(old_file);
        if (entry.name == QLatin1String("sensors")) {
            QSettings sensors(new_file, QSettings::IniFormat);
            if (sensors.contains("hiddenbars")) {
                sensors.setValue("hiddensensors", sensors.value("hiddenbars"));
                sensors.remove("hiddenbars");
            }
        }
    }

    const QString panel_id = QLatin1String(panelconfig::default_panel_id);
    for (const char *key : {panelconfig::position, panelconfig::autohide, panelconfig::autohide_delay}) {
        if (panel_settings.contains(key))
            panel_settings.setValue(panel_id + "/" + key, panel_settings.value(key));
        panel_settings.remove(key);
    }
    panel_settings.remove(QStringLiteral("plugins"));
    panelconfig::writeApplets(panel_settings, panel_id, applets);
    panel_settings.sync();
    if (panel_settings.status() != QSettings::NoError)
        return;
    for (const QString &file : std::as_const(old_files))
        QFile::remove(file);
}

// The free space used to go to the taskbar, or else after the last applet.
void add_stretchers(QSettings &panel_settings){
    const QString stretcher = QLatin1String(panelconfig::stretcher_name);
    const QList<panelconfig::PanelEntry> panels = panelconfig::readPanels(panel_settings);
    QSet<QString> used_ids;
    for (const panelconfig::PluginEntry &entry : panelconfig::allApplets(panels))
        used_ids.insert(entry.id);
    for (const panelconfig::PanelEntry &panel : panels) {
        qsizetype after = panel.applets.size() - 1;
        bool has_stretcher = false;
        for (qsizetype i = 0; i < panel.applets.size(); ++i) {
            has_stretcher |= panel.applets.at(i).name == stretcher;
            if (panel.applets.at(i).name == QLatin1String("taskbar"))
                after = i;
        }
        if (panel.applets.isEmpty() || has_stretcher)
            continue;
        QList<panelconfig::PluginEntry> applets = panel.applets;
        const QString id = panelconfig::makeInstanceId(stretcher, used_ids);
        used_ids.insert(id);
        applets.insert(after + 1, {stretcher, id});
        panelconfig::writeApplets(panel_settings, panel.id, applets);
    }
}

} // namespace

SettingsUpgradeManager::SettingsUpgradeManager(QObject *parent, const QString &defaultsDir, const QString &configDir)
    : QObject{parent}, defaults_dir_path(defaultsDir), is_live(configDir.isEmpty()){
    if (is_live) {
        config_dir_path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
            + QStringLiteral("/Forest");
        settings = new QSettings(QStringLiteral("Forest"), QStringLiteral("Forest"), this);
    } else {
        config_dir_path = configDir;
        settings = new QSettings(config_file(QStringLiteral("Forest")), QSettings::IniFormat, this);
    }
}

QString SettingsUpgradeManager::config_file(const QString &name) const {
    return QDir(config_dir_path).filePath(name + QStringLiteral(".conf"));
}

QString SettingsUpgradeManager::instance_file(const QString &id) const {
    return QDir(config_dir_path).filePath(QStringLiteral("panel/") + id + QStringLiteral(".conf"));
}

bool SettingsUpgradeManager::has_config(const QString &name) const {
    return QFile::exists(config_file(name));
}

void SettingsUpgradeManager::perform_upgrades(){
    const QString version = settings->value(QStringLiteral("version")).toString();
    QSettings default_settings(QDir(defaults_dir_path).filePath(QStringLiteral("Forest.conf")), QSettings::IniFormat);
    const QString current_version = default_settings.value(QStringLiteral("version")).toString();

    if (version.isEmpty()) {
        load_defaults();
        return;
    }

    if (version == current_version)
        return;

    upgrade_to_version(current_version);
}

void SettingsUpgradeManager::upgrade_to_version(const QString &targetVersion){
    const QString version = settings->value(QStringLiteral("version")).toString();
    if (version.isEmpty() || targetVersion.isEmpty() || version == targetVersion)
        return;

    const QMap<QVector<int>, std::function<void()>> upgrade_map = {
        {{0,7,9}, [this](){ this->upgrade_0_7_9(); }},
        {{0,9,0}, [this](){ this->upgrade_0_9_0(); }},
        {{0,10,0}, [this](){ this->upgrade_0_10_0(); }},
        {{0,10,1}, [this](){ this->upgrade_0_10_1(); }},
        {{0,11,1}, [this](){ this->upgrade_0_11_1(); }},
        {{0,12,0}, [this](){ this->upgrade_0_12_0(); }},
        {{0,13,0}, [this](){ this->upgrade_0_13_0(); }},
        {{0,16,0}, [this](){ this->upgrade_0_16_0(); }},
        {{0,17,0}, [this](){ this->upgrade_0_17_0(); }},
    };

    const QVector<int> existing_version = parse_version(version);
    const QVector<int> target_version = parse_version(targetVersion);
    if (existing_version >= target_version)
        return;

    for (auto it = upgrade_map.begin(); it != upgrade_map.end(); ++it) {
        if (it.key() > existing_version && it.key() <= target_version) {
            QStringList v_parts;
            for (int part : it.key())
                v_parts << QString::number(part);
            qDebug() << "Upgrading settings to version " + v_parts.join(".");
            it.value()();
        }
    }

    settings->setValue(QStringLiteral("version"), targetVersion);
    settings->sync();
}

void SettingsUpgradeManager::load_defaults(){
    qDebug() << "Loading default settings...";

    QDir defaults_dir(defaults_dir_path);
    if (!defaults_dir.exists()) {
        qDebug() << "Failed to load default settings. " << defaults_dir_path << " does not exist.";
        return;
    }

    // Only fill in what's missing: a config without `version` may still hold the user's settings.
    QDir().mkpath(config_dir_path);

    foreach(QString conf_file, defaults_dir.entryList({"*.conf"}, QDir::Files)){
        QString src_path = defaults_dir_path + "/" + conf_file;
        QString dest_path = config_dir_path + "/" + conf_file;
        if(QFile::exists(dest_path)) continue;
        qDebug() << "Copying " << src_path << "to" << dest_path;
        if(!QFile::copy(src_path, dest_path))
            qDebug() << "Failed to copy " << src_path << "to" << dest_path;
    }
}

void SettingsUpgradeManager::upgrade_0_7_9(){
    settings->remove("needDefaults"); // Using version key now
}

void SettingsUpgradeManager::upgrade_0_9_0(){
    if (is_live) {
        QString hotkey = next_free_key(settings, "hotkeys", "item-", "keysequence", "Meta+L");
        if (!hotkey.isEmpty()){
            settings->setValue(hotkey + "/action", "loginctl lock-session");
            settings->setValue(hotkey + "/description", "Lock screen");
            settings->setValue(hotkey + "/keysequence", "Meta+L");
        }
    }
    // gnome-screenshot can't capture under Biome, and show desktop moved off
    // /org/forest/hotkeys; customized actions are left alone.
    settings->beginGroup("hotkeys");
    foreach (QString child, settings->childGroups()){
        QString action = settings->value(child + "/action").toString();
        if (action == "gnome-screenshot")
            settings->setValue(child + "/action", "forest-screenshot");
        else if (action == "gnome-screenshot -w"){
            settings->setValue(child + "/action", "forest-screenshot --region");
            settings->setValue(child + "/description", "screenshot region");
        }
        else if (action == "DBUS:bus=Session,service=org.forest,path=/org/forest/hotkeys,method=showdesktop")
            settings->setValue(child + "/action", "DBUS:bus=Session,service=org.forest,path=/org/forest/showdesktop,method=toggle");
    }
    settings->endGroup();

    if (has_config(QStringLiteral("Panel"))) {
        QSettings panel_settings(config_file(QStringLiteral("Panel")), QSettings::IniFormat);
        panel_settings.beginGroup("plugins");
        foreach (QString child, panel_settings.childGroups())
            if (panel_settings.value(child + "/path").toString() == "seperator")
                panel_settings.setValue(child + "/path", "separator");
        panel_settings.endGroup();
    }
}

void SettingsUpgradeManager::upgrade_0_11_1(){
    // Wallpaper mode is stored by name now; the old ints were 0 Fill, 1 Fit, 2 Stretch, 3 Tile (dropped), 4 Center.
    const QStringList legacy_modes{"Fill", "Fit", "Stretch", "Fill", "Center"};
    bool is_int = false;
    const int mode = settings->value("desktop/imagemode").toString().toInt(&is_int);
    if (is_int)
        settings->setValue("desktop/imagemode", legacy_modes.value(mode, "Fill"));

    // Hotkeys store a shortcuts-spec `trigger` now, not a Qt `keysequence`.
    settings->beginGroup("hotkeys");
    foreach (QString child, settings->childGroups()){
        const QString legacy = settings->value(child + "/keysequence").toString();
        if (legacy.isEmpty() && !settings->contains(child + "/keysequence")) continue;
        const QString trigger = hotkeyconfig::triggerFromLegacy(legacy);
        if (trigger.isEmpty())
            qWarning() << "Hotkey" << child << "has an unconvertible keysequence" << legacy << "- left unbound";
        else if (!settings->contains(child + "/trigger"))
            settings->setValue(child + "/trigger", trigger);
        settings->remove(child + "/keysequence");
    }
    settings->endGroup();
}

void SettingsUpgradeManager::upgrade_0_12_0(){
    // Desktop icon positions are keyed by filename now, not absolute path (nested QSettings groups).
    const QString prefix = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation).mid(1) + "/";
    settings->beginGroup("desktopicons");
    foreach (QString key, settings->allKeys()){
        if (!key.contains('/')) continue;
        const QString name = key.mid(prefix.size());
        if (key.startsWith(prefix) && !name.contains('/') && !settings->contains(name))
            settings->setValue(name, settings->value(key));
        settings->remove(key);
    }
    settings->endGroup();

    // Old defaults shipped iconsize=32 and margins/bottom=26 while icons drew at 48 px; drop both.
    settings->remove("desktop/margins");
    if (settings->value("desktop/iconsize").toInt() == 32)
        settings->remove("desktop/iconsize");
}

void SettingsUpgradeManager::upgrade_0_13_0(){
    // Volume hotkeys moved from the volume panel applet to services-app (/org/forest/volume);
    // shipped brightnessctl shell commands moved to /org/forest/brightness;
    // mainmenu and showdesktop gained explicit D-Bus interface names.
    static const QHash<QString, QString> methodMap = {
        {QStringLiteral("volumeup"), QStringLiteral("volumeUp")},
        {QStringLiteral("volumedown"), QStringLiteral("volumeDown")},
        {QStringLiteral("togglemuted"), QStringLiteral("toggleMute")},
    };
    static const QHash<QString, QString> brightnessShellMap = {
        {QStringLiteral("bash -c \"brightnessctl set $((`brightnessctl get`-100))\""), QStringLiteral("brightnessDown")},
        {QStringLiteral("bash -c \"brightnessctl set $((`brightnessctl get`+100))\""), QStringLiteral("brightnessUp")},
    };
    static const QHash<QString, QString> interfaceBackfill = {
        {QLatin1String(forestbus::mainmenu.path), QLatin1String(forestbus::mainmenu.interface)},
        {QLatin1String(forestbus::showdesktop.path), QLatin1String(forestbus::showdesktop.interface)},
    };
    auto enableOnLockscreen = [&](const QString &child) {
        const QString key = child + "/" + hotkeyconfig::kAllowOnLockscreenKey;
        if (!settings->contains(key))
            settings->setValue(key, true);
    };
    settings->beginGroup("hotkeys");
    foreach (QString child, settings->childGroups()){
        const QString action = settings->value(child + "/action").toString();
        const QString brightnessMethod = brightnessShellMap.value(action);
        if (!brightnessMethod.isEmpty()) {
            DBusHotkeyAction updated;
            updated.service = QLatin1String(forestbus::brightness.service);
            updated.path = QLatin1String(forestbus::brightness.path);
            updated.interface = QLatin1String(forestbus::brightness.interface);
            updated.method = brightnessMethod;
            settings->setValue(child + "/action", hotkeyconfig::formatDBusAction(updated));
            enableOnLockscreen(child);
            continue;
        }
        const auto parsed = hotkeyconfig::parseDBusAction(action);
        if (!parsed || parsed->systemBus || parsed->service != QLatin1String(forestbus::service))
            continue;
        if (parsed->path == QLatin1String(forestbus::volume.path)
            || parsed->path == QLatin1String(forestbus::brightness.path)) {
            enableOnLockscreen(child);
            continue;
        }
        if (parsed->interface.isEmpty()) {
            const QString iface = interfaceBackfill.value(parsed->path);
            if (!iface.isEmpty()) {
                DBusHotkeyAction updated = *parsed;
                updated.interface = iface;
                settings->setValue(child + "/action", hotkeyconfig::formatDBusAction(updated));
                continue;
            }
        }
        if (parsed->path != QLatin1String("/org/forest/panel/volume"))
            continue;
        const QString newMethod = methodMap.value(parsed->method);
        if (newMethod.isEmpty())
            continue;
        DBusHotkeyAction updated = *parsed;
        updated.path = QLatin1String(forestbus::volume.path);
        updated.interface = QLatin1String(forestbus::volume.interface);
        updated.method = newMethod;
        settings->setValue(child + "/action", hotkeyconfig::formatDBusAction(updated));
        enableOnLockscreen(child);
    }
    settings->endGroup();

    // Drop legacy ALSA volume keys (WirePlumber persists levels and default sink).
    if (has_config(QStringLiteral("Volume Manager"))) {
        QSettings volumeSettings(config_file(QStringLiteral("Volume Manager")), QSettings::IniFormat);
        volumeSettings.remove("autosave");
        volumeSettings.remove("master");
        foreach (QString group, volumeSettings.childGroups()) {
            if (volumeSettings.contains(group + "/volume") || volumeSettings.contains(group + "/show"))
                volumeSettings.remove(group);
        }
    }
}

void SettingsUpgradeManager::upgrade_0_10_1(){
    // Plugin dir moved from /usr/lib/forest to the build's libdir (/usr/lib64/forest on Fedora).
    if (has_config(QStringLiteral("Panel"))) {
        QSettings panel_settings(config_file(QStringLiteral("Panel")), QSettings::IniFormat);
        panel_settings.beginGroup("plugins");
        foreach (QString child, panel_settings.childGroups()){
            QString path = panel_settings.value(child + "/path").toString();
            if (path.startsWith("/usr/lib/forest/"))
                panel_settings.setValue(child + "/path", QString(FOREST_LIB_DIR) + path.mid(15));
        }
        panel_settings.endGroup();
    }
}

void SettingsUpgradeManager::upgrade_0_10_0(){
    // forest-settings loads every module in <libdir>/forest/settings now.
    settings->beginGroup("plugins");
    foreach (QString child, settings->childGroups())
        if (settings->value(child + "/settings-only", false).toBool())
            settings->remove(child);
    settings->endGroup();

    // Sensor Monitor keys sensors by chip + label now; the shown sensor and bar choices reset.
    if (has_config(QStringLiteral("Temperature Monitor"))) {
        QSettings sensors(config_file(QStringLiteral("Temperature Monitor")), QSettings::IniFormat);
        foreach (QString key, sensors.childKeys())
            if (key.endsWith("Barenabled") || key == "ChipIndex" || key == "sensorlist" || key == "displayheight")
                sensors.remove(key);
    }

    // Hold-to-repeat for the shipped volume/brightness hotkeys; customized actions are left alone.
    const QStringList repeating = {
        "DBUS:bus=Session,service=org.forest,path=/org/forest/panel/volume,method=volumeup",
        "DBUS:bus=Session,service=org.forest,path=/org/forest/panel/volume,method=volumedown",
        "bash -c \"brightnessctl set $((`brightnessctl get`-100))\"",
        "bash -c \"brightnessctl set $((`brightnessctl get`+100))\"",
    };
    settings->beginGroup("hotkeys");
    foreach (QString child, settings->childGroups())
        if (repeating.contains(settings->value(child + "/action").toString()) && !settings->contains(child + "/repeat"))
            settings->setValue(child + "/repeat", true);
    settings->endGroup();
}

void SettingsUpgradeManager::upgrade_0_16_0(){
    if (is_live)
        migrate_menu_hit_counts(config_file(QStringLiteral("Main Menu")));

    // Migrate hand-numbered item-NNNN / plug-NNNN / launch-NNNN lists to QSettings arrays.
    migrate_group_list_to_array(*settings, QStringLiteral("hotkeys"));
    migrate_group_list_to_array(*settings, QStringLiteral("plugins"));

    if (has_config(QStringLiteral("Session"))) {
        QSettings session_settings(config_file(QStringLiteral("Session")), QSettings::IniFormat);
        migrate_group_list_to_array(session_settings, QStringLiteral("Autostart"));
    }

    if (has_config(QStringLiteral("Quicklaunch"))) {
        QSettings quicklaunch_settings(config_file(QStringLiteral("Quicklaunch")), QSettings::IniFormat);
        if (!quicklaunch_settings.contains(QStringLiteral("launchers/size"))) {
            quicklaunch_settings.beginGroup(QStringLiteral("launchers"));
            const QStringList keys = quicklaunch_settings.childKeys();
            QStringList paths;
            paths.reserve(keys.size());
            for (const QString &key : keys)
                paths.append(quicklaunch_settings.value(key).toString());
            quicklaunch_settings.endGroup();

            if (!paths.isEmpty()) {
                quicklaunch_settings.remove(QStringLiteral("launchers"));
                quicklaunch_settings.beginWriteArray(QStringLiteral("launchers"), paths.size());
                for (int i = 0; i < paths.size(); ++i) {
                    quicklaunch_settings.setArrayIndex(i);
                    quicklaunch_settings.setValue(QStringLiteral("path"), paths.at(i));
                }
                quicklaunch_settings.endArray();
            }
        }
        quicklaunch_settings.sync();
    }

    if (has_config(QStringLiteral("Panel"))) {
        QSettings panel_settings(config_file(QStringLiteral("Panel")), QSettings::IniFormat);
        migrate_group_list_to_array(panel_settings, QStringLiteral("plugins"));
        migrate_panel_plugins_to_names(panel_settings);
        replace_windowlist_with_taskbar(panel_settings, config_dir_path);
        migrate_to_panel_groups(panel_settings, config_dir_path);
        add_stretchers(panel_settings);
    }
}

void SettingsUpgradeManager::upgrade_0_17_0(){
    if (settings->value(QStringLiteral("desktop/wallpaper")).toString()
        == QLatin1String("/usr/share/wallpapers/forest/forest.jpg")) {
        settings->setValue(QStringLiteral("desktop/wallpaper"),
                           QStringLiteral("/usr/share/wallpapers/forest/forest.svg"));
    }
}
