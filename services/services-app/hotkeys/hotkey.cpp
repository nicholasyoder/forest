// SPDX-License-Identifier: LGPL-3.0-or-later

#include "hotkey.h"

globalhotkey::globalhotkey(const QString &id, const QString &description, const QString &trigger, HK_Type type)
    : hotkey_id(id), hotkey_description(description), hotkey_trigger(trigger), hotkey_type(type) {
    qDebug() << "Add Global Hotkey:" << id << trigger;
    // Repeats run without a token: tokens are single-use.
    connect(&repeatTimer, &QTimer::timeout, this, [this]() { exec(); });
    // A lost Deactivated must not leave the action repeating forever.
    repeatCap.setSingleShot(true);
    repeatCap.setInterval(hotkeyconfig::kMaxRepeatMs);
    connect(&repeatCap, &QTimer::timeout, this, &globalhotkey::release);
}

void globalhotkey::setRepeatInterval(int intervalMs){
    repeatTimer.stop();
    repeatTimer.setInterval(qMax(intervalMs, 0));
}

void globalhotkey::press(const QString &activationToken){
    exec(activationToken);
    if (repeatTimer.interval() > 0) {
        repeatTimer.start();
        repeatCap.start();
    }
}

void globalhotkey::release(){
    repeatTimer.stop();
    repeatCap.stop();
}

void globalhotkey::exec(const QString &activationToken){
    if (hotkey_type == Type_Exec)
        hotkeyconfig::executeCommand(shcommand, activationToken);
    else
        hotkeyconfig::executeDBusAction(dbusaction, hotkey_id, activationToken, this);
}
