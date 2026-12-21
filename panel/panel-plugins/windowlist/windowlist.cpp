// SPDX-License-Identifier: LGPL-3.0-or-later

#include "windowlist.h"
#include "appindex.h"
#include "toplevelcapture.h"
#include "windowlistconfig.h"

#include <QSettings>

windowlist::windowlist(const PanelAppletContext &context, QWidget *parent)
    : QWidget(parent), tracker(context.toplevelTracker), apps(context.appIndex)
{
    // Preload capture globals in this plugin module (toplevels is statically linked per DSO).
    ToplevelCapture::preload();

    auto *baseLayout = new QHBoxLayout;
    baseLayout->addLayout(mainlayout);
    baseLayout->setContentsMargins(QMargins(0, 0, 0, 0));
    baseLayout->setSpacing(0);
    mainlayout->setContentsMargins(QMargins(0, 0, 0, 0));
    mainlayout->setSpacing(0);
    auto *swidget = new QWidget;
    baseLayout->addWidget(swidget);
    setLayout(baseLayout);

    ipopup = new imagepopup(this);

    loadsettings();

    if (apps) {
        connect(apps, &AppIndex::changed, this, [this] {
            for (windowbutton *wbt : std::as_const(button_list))
                wbt->updateIcon();
        });
    }
    if (tracker) {
        connect(tracker, &ToplevelTracker::workspaceMembershipChanged, this, &windowlist::refreshVisibility);
        connect(tracker, &ToplevelTracker::toplevelAdded, this, &windowlist::onWindowAdded);
        for (ForeignToplevelHandle *handle : tracker->toplevels()) {
            onWindowAdded(handle);
            if (handle->isReady())
                onWindowChanged(handle);
        }
    }
}

windowlist::~windowlist()
{
    delete ipopup;
}

void windowlist::reloadSettings()
{
    loadsettings();
    for (windowbutton *wbt : std::as_const(button_list))
        wbt->setMaximumWidth(maxbtsize);
}

void windowlist::loadsettings()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Window List"));
    settings.sync();
    ipopup->set_enabled(settings.value(windowlistconfig::showthumbnails, windowlistconfig::showthumbnails_default).toBool());
    ipopup->set_preview_width(settings.value(windowlistconfig::previewsize, windowlistconfig::previewsize_default).toInt());
    maxbtsize = settings.value(windowlistconfig::maxbuttonsize, windowlistconfig::maxbuttonsize_default).toInt();
}

void windowlist::onWindowAdded(ForeignToplevelHandle *handle)
{
    connect(handle, &ForeignToplevelHandle::changed, this, &windowlist::onWindowChanged);
    connect(handle, &ForeignToplevelHandle::closed, this, &windowlist::onWindowRemoved);
}

// The button is created on the first `done`, once title/app_id are known.
void windowlist::onWindowChanged(ForeignToplevelHandle *handle)
{
    if (windowbutton *wbt = button_list.value(handle)) {
        wbt->syncFromHandle();
        return;
    }

    auto *wbt = new windowbutton(handle, tracker ? tracker->workspaces() : nullptr, apps);
    connect(wbt, &windowbutton::moved, this, &windowlist::onButtonMoved);
    connect(wbt, &windowbutton::mouseEnter, ipopup, &imagepopup::btmouseEnter);
    connect(wbt, &windowbutton::mouseLeave, ipopup, &imagepopup::btmouseLeave);
    connect(wbt, &windowbutton::request_ipopup_close, ipopup, &imagepopup::closepopup);
    wbt->setMaximumWidth(maxbtsize);
    mainlayout->addWidget(wbt, 1);
    button_list[handle] = wbt;

    refreshVisibility();
}

void windowlist::onWindowRemoved(ForeignToplevelHandle *handle)
{
    if (windowbutton *wbt = button_list.take(handle)) {
        ipopup->buttonRemoved(wbt);
        mainlayout->removeWidget(wbt);
        wbt->close();
        wbt->deleteLater();
    }
}

void windowlist::refreshVisibility()
{
    if (!tracker)
        return;
    for (windowbutton *wbt : std::as_const(button_list))
        wbt->setVisible(tracker->isOnActiveWorkspace(wbt->toplevelHandle()));
}

void windowlist::onButtonMoved(windowbutton *wbt, bool left)
{
    int index = mainlayout->indexOf(wbt);

    if (left) {
        if (index != 0) {
            QLayoutItem *item = mainlayout->takeAt(index);
            mainlayout->insertWidget(index - 1, item->widget(), 1);
        }
    } else {
        if (index != mainlayout->count() - 1) {
            QLayoutItem *item = mainlayout->takeAt(index);
            mainlayout->insertWidget(index + 1, item->widget(), 1);
        }
    }
}
