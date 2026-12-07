// SPDX-License-Identifier: LGPL-3.0-or-later

#include "services.h"

services::services(){

}

void services::setupPlug(){
    fhotkeys = new foresthotkeys;
    fhotkeys->setup();

    fnotify = new notify;
    fnotify->setup();

    fpolkit = new polkitagent;

    fshowdesktop = new ShowDesktop;
    fshowdesktop->setup();

    fsystemtray = new StatusNotifierWatcher;
    fsystemtray->setup();

    fdisplays = new Displays;
    fdisplays->setup();
    connect(fdisplays, &Displays::hotkeysChanged, fhotkeys, &foresthotkeys::reloadhotkeys);

    fbrightness = new BrightnessService;
    fbrightness->setup();

    fnightlight = new NightLight;
    fnightlight->setup();

    fmounts = new MountsService;
    fmounts->setup();

    fvolume = new VolumeService;
    fvolume->setup();

    fclipboard = new ClipboardService;
    fclipboard->setup();

    fcrashrecovery = new CrashRecovery(fnotify, this);
    fcrashrecovery->setup();
}
