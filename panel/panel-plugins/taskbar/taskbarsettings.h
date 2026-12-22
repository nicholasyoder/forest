// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARSETTINGS_H
#define TASKBARSETTINGS_H

#include "settings_plugin_interface.h"

class TaskbarSettings : public QObject, settings_plugin_interface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_SETTINGS_PLUGIN_IID FILE "taskbarsettings.json")
    Q_INTERFACES(settings_plugin_interface)

public:
    QList<settings_page *> pages() override;
};

#endif // TASKBARSETTINGS_H
