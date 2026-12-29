// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DESKTOPPROFILESSETTINGS_H
#define DESKTOPPROFILESSETTINGS_H

#include <QList>
#include <QObject>
#include <QString>

#include <optional>

#include "desktopprofiles.h"
#include "listwidget.h"
#include "settings_plugin_interface.h"

class PresetItemDelegate;
class QLabel;
class UndoBar;

class DesktopProfilesSettings : public QObject
{
    Q_OBJECT
public:
    explicit DesktopProfilesSettings(QObject *parent = nullptr,
                                     std::optional<desktopprofiles::Paths> paths = std::nullopt);

    settings_page *get_settings_item() { return settings_item; }

private slots:
    void reload_profiles();
    void save_current_setup();
    void update_active_profile();
    void activate_profile(const QString &id);
    void rename_profile(const QString &id);
    void delete_profile(const QString &id);
    void undo_last_switch();

private:
    desktopprofiles::Paths effective_paths() const;
    const desktopprofiles::ProfileInfo *find_profile(const QString &id) const;
    void apply_profile(const QString &id, bool show_undo);
    void refresh_ui();

    std::optional<desktopprofiles::Paths> custom_paths;
    settings_page *settings_item = nullptr;

    ListWidget *preset_list = nullptr;
    PresetItemDelegate *list_delegate = nullptr;

    QLabel *warning_label = nullptr;
    UndoBar *undo_bar = nullptr;

    QList<desktopprofiles::ProfileInfo> profiles;
    QString active_id;
    bool active_modified = false;
};

#endif // DESKTOPPROFILESSETTINGS_H
