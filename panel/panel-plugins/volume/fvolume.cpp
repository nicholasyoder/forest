// SPDX-License-Identifier: LGPL-3.0-or-later

#include <QFileSystemWatcher>
#include <QLabel>

#include "fvolume.h"
#include "volumeconfig.h"

fvolume::fvolume() : panelbutton(Icon) {}

void fvolume::setupPlug(QBoxLayout *layout, QList<QAction*> itemlist){
    layout->addWidget(this);
    setIcon("audio-volume-muted");

    save_runner = new RunOnce(1000, this);
    connect(save_runner, &RunOnce::activated, this, &fvolume::save_volumes);

    popup_layout = new QVBoxLayout;
    popupbox = new popup(popup_layout, this, CenteredOnWidget);

    pmenu = new QMenu;
    pmenu->addActions(itemlist);
    pmenu->addAction(QIcon::fromTheme("reload"), "Re-scan devices", this, &fvolume::loadsettings);
    pmenu->addAction(QIcon::fromTheme("audio-volume-muted"), "Toggle Muted", this, &fvolume::togglemuted);

    connect(this, &fvolume::leftclicked, popupbox, &popup::showpopup);
    connect(this, &fvolume::rightclicked, this, [this]{ popupMenuOnLauncher(pmenu, this, CenteredOnWidget); });
    connect(this, &fvolume::mouseReleased, this, &fvolume::handlemouseReleased);

    loadsettings();
    updateicon();

    QFileSystemWatcher *watcher = new QFileSystemWatcher(this);
    watcher->addPath("/dev/snd");
    RunOnce* runner = new RunOnce(1000, this);
    connect(watcher, &QFileSystemWatcher::directoryChanged, runner, &RunOnce::try_activate);
    connect(runner, &RunOnce::activated, this, &fvolume::loadsettings);

    QDBusConnection::sessionBus().registerObject("/org/forest/panel/volume", this, QDBusConnection::ExportScriptableSlots);
}

void fvolume::wheelEvent(QWheelEvent *event){
    if (!master_device) return;

    // Vertical only; hi-res wheels send deltas under one 120-unit notch.
    wheel_accum += event->angleDelta().y();
    if (const int steps = wheel_accum / 120) {
        wheel_accum -= steps * 120;
        master_device->setVolume(master_device->volume() + steps * 2);
    }
    event->accept();
}

void fvolume::loadsettings(){
    if(audioengine)
        delete audioengine;
    audioengine = new AlsaEngine(this);
    master_device = nullptr;

    QSettings settings("Forest", "Volume Manager");
    settings.sync();
    autosave = settings.value(volumeconfig::autosave, volumeconfig::autosave_default).toBool();

    AudioDevice *first_dev = audioengine->sinks().isEmpty() ? nullptr : audioengine->sinks().first();
    QString master = settings.value(volumeconfig::master, first_dev ? first_dev->description() : "").toString();

    // Clear the existing layout
    QLayoutItem *item;
    while ((item = popup_layout->takeAt(0)) != nullptr) {
        if (item->layout()) {
            QLayout *layout = item->layout();
            QLayoutItem *childItem;
            while ((childItem = layout->takeAt(0)) != nullptr) {
                if (childItem->widget()) {
                    delete childItem->widget();
                }
                delete childItem;
            }
        } else if (item->widget()) {
            delete item->widget();
        }
        delete item;
    }

    // Load audio devices
    AudioDevice *fallback_master = nullptr;
    foreach(AudioDevice *dev, audioengine->sinks()){
        qDebug() << "Detected audio device: " << dev->name() << dev->description();

        if(!fallback_master) fallback_master = dev; // set first device found to be the fallback master device
        if(dev->description() == master) master_device = dev;

        if (settings.value(volumeconfig::show(dev->description()), volumeconfig::show_default).toBool() == true){
            QVBoxLayout *device_layout = new QVBoxLayout;
            QLabel* label = new QLabel(dev->name());
            device_layout->addWidget(label);
            QSlider *slider = new QSlider(Qt::Horizontal);
            device_layout->addWidget(slider);
            slider->setRange(0, audioengine->volumeMax(dev));
            if(autosave){
                int current_volume = dev->volume();
                int saved_volume = settings.value(volumeconfig::volume(dev->description()), current_volume).toInt();
                slider->setValue(saved_volume);
                if(current_volume != saved_volume)
                    dev->setVolume(saved_volume);
                connect(dev, &AudioDevice::volumeChanged, save_runner, &RunOnce::try_activate);
            }
            else{
                slider->setValue(dev->volume());
            }
            connect(slider, &QSlider::valueChanged, dev, &AudioDevice::setVolume);
            connect(dev, &AudioDevice::volumeChanged, slider, &QSlider::setValue);
            popup_layout->addLayout(device_layout);
        }
    }

    if(!master_device) master_device = fallback_master; // set master to fallback if no device matched the master saved in the settings
    if(master_device){ // fallback could also be null if no audio devices were found
        connect(master_device, &AudioDevice::volumeChanged, this, &fvolume::volumechanged);
        connect(master_device, &AudioDevice::muteChanged, this, &fvolume::mutechanged);
        master_volume = master_device->volume();
        master_muted = master_device->mute();
    }
}

void fvolume::save_volumes(){
    QSettings settings("Forest", "Volume Manager");
    foreach(AudioDevice *dev, audioengine->sinks()){
        if (settings.value(volumeconfig::show(dev->description()), volumeconfig::show_default).toBool() == true)
            settings.setValue(volumeconfig::volume(dev->description()), dev->volume());
    }
}

void fvolume::setvolume(int value){
    if (master_device)
        master_device->setVolume(value);
}

void fvolume::togglemuted(){
    if (master_device)
        master_device->setMute(!master_muted);
}

void fvolume::volumechanged(int value){
    master_volume = value;
    updateicon();
}

void fvolume::mutechanged(bool state){
    master_muted = state;
    updateicon();
}

void fvolume::updateicon(){
    qreal max = audioengine->volumeMax(master_device);
    qreal lowmax = max * 0.33;
    qreal mediummax = max * 0.66;

    QString ico;
    if (master_muted == true){
        ico = "audio-volume-muted";
    }
    else{
        if (master_volume < 1)
            ico = "audio-volume-muted";
        else if (master_volume < lowmax)
            ico = "audio-volume-low";
        else if (master_volume < mediummax)
            ico = "audio-volume-medium";
        else
            ico = "audio-volume-high";
    }

    setIcon(geticon(ico));
}

void fvolume::handlemouseReleased(QMouseEvent *event){
    if (event->button() == Qt::MiddleButton)
        togglemuted();
}
