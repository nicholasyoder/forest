// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef HARDWAREPAGE_H
#define HARDWAREPAGE_H

#include <QObject>

#include "../../library/pluginutills/settings_plugin_interface.h"
#include "hardwareinfo.h"

class HardwarePage : public QObject
{
    Q_OBJECT
public:
    HardwarePage();

public slots:
    settings_page* get_settings_item(){ return settings_item; }

private slots:
    void load_hardware();
    void reload_hardware();

private:
    static void add_info_row(settings_widget_group *group, const QString &name,
                             const QString &value, const QString &description = QString());
    static QWidget *make_device_panel(const QString &placeholder,
                                      const QStringList &headers,
                                      const QList<QStringList> &rows,
                                      const QStringList &details,
                                      const QStringList &search_blobs);

    HardwareInfo current_info;
    settings_page *settings_item = nullptr;
};

#endif // HARDWAREPAGE_H
