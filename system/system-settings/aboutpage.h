// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef ABOUTPAGE_H
#define ABOUTPAGE_H

#include <QLabel>
#include <QObject>

#include "../../library/pluginutills/settings_plugin_interface.h"

class AboutPage : public QObject
{
    Q_OBJECT
public:
    AboutPage();

public slots:
    settings_page* get_settings_item(){ return settings_item; }

private slots:
    void load_about_data();

private:
    QLabel *make_info_label();

    QLabel *logo_label = nullptr;
    QLabel *logo_image = nullptr;
    QLabel *os_name_label = nullptr;
    QLabel *kernel_version_label = nullptr;
    QLabel *cpu_model_label = nullptr;
    QLabel *architecture_label = nullptr;
    QLabel *memory_label = nullptr;
    QLabel *graphics_label = nullptr;
    QLabel *storage_label = nullptr;
    QLabel *hostname_label = nullptr;

    settings_page *settings_item = nullptr;
};

#endif // ABOUTPAGE_H
