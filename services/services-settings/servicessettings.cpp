// SPDX-License-Identifier: LGPL-3.0-or-later

#include "servicessettings.h"

ServicesSettings::ServicesSettings()
{

}

QList<settings_page*> ServicesSettings::pages(){
    hotkey_settings = new HotkeySettings;
    notfications_settings = new NotificationsSettings;
    clipboard_settings = new ClipboardServiceSettings(this);
    return {hotkey_settings->get_settings_item(),
            notfications_settings->get_settings_item(),
            clipboard_settings->page()};
}

ServicesSettings::~ServicesSettings(){

}
