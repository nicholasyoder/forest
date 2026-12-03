// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDSERVICESETTINGS_H
#define CLIPBOARDSERVICESETTINGS_H

#include <QObject>
#include "settings_plugin_interface.h"

class ClipboardServiceSettings : public QObject {
    Q_OBJECT

public:
    explicit ClipboardServiceSettings(QObject *parent = nullptr);
    settings_page *page() const { return m_page; }

private:
    settings_page *m_page = nullptr;
};

#endif // CLIPBOARDSERVICESETTINGS_H
