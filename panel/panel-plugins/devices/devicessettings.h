// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DEVICESSETTINGS_H
#define DEVICESSETTINGS_H

#include "settings_plugin_interface.h"

class DevicesSettings : public QObject, panel_page_interface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_PAGE_IID FILE "devicessettings.json")
    Q_INTERFACES(panel_page_interface)

public:
    settings_page *create_page(const panel_page_context &context) override;
};

#endif // DEVICESSETTINGS_H
