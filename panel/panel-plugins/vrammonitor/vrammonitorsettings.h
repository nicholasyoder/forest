// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef VRAMMONITORSETTINGS_H
#define VRAMMONITORSETTINGS_H

#include "settings_plugin_interface.h"

class VramMonitorSettings : public QObject, panel_page_interface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_PAGE_IID FILE "vrammonitorsettings.json")
    Q_INTERFACES(panel_page_interface)

public:
    settings_page *create_page(const panel_page_context &context) override;
};

#endif // VRAMMONITORSETTINGS_H
