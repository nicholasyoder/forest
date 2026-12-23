// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDSETTINGS_H
#define CLIPBOARDSETTINGS_H

#include "settings_plugin_interface.h"

class ClipboardSettings : public QObject, panel_page_interface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_PAGE_IID FILE "clipboardsettings.json")
    Q_INTERFACES(panel_page_interface)

public:
    settings_page *create_page(const panel_page_context &context) override;
};

#endif // CLIPBOARDSETTINGS_H
