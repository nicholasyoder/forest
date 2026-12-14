// SPDX-License-Identifier: LGPL-3.0-or-later

#include "deskswitch.h"

deskswitch::deskswitch(const PanelAppletContext &context, QWidget *parent)
    : panelbutton(Custom, parent)
{
    basehlayout = new QHBoxLayout(this);
    basehlayout->setContentsMargins(QMargins(0, 0, 0, 0));
    basehlayout->setSpacing(0);

    workspaces = context.toplevelTracker ? context.toplevelTracker->workspaces() : nullptr;
    if (workspaces) {
        connect(workspaces, &WorkspaceTracker::changed, this, &deskswitch::onWorkspacesChanged);
        onWorkspacesChanged();
    }
}

void deskswitch::setupbts()
{
    dbuttons.clear();
    QLayoutItem *child;
    while ((child = basehlayout->takeAt(0)) != nullptr) {
        delete child->widget();
        delete child;
    }

    if (!workspaces)
        return;
    for (int index = 0; index < workspaces->count(); index++) {
        auto *bt = new deskbutton(index);
        basehlayout->addWidget(bt);
        connect(bt, &deskbutton::clicked, this, &deskswitch::switchtodesk);
        connect(this, &deskswitch::activate, bt, &deskbutton::setactive);
        dbuttons << bt;
    }
}

void deskswitch::switchtodesk(int index)
{
    if (!workspaces || index < 0 || index >= workspaces->count())
        return;

    workspaces->activate(index);
    emit activate(index);
}

void deskswitch::onWorkspacesChanged()
{
    if (!workspaces)
        return;
    if (workspaces->count() != dbuttons.length())
        setupbts();

    emit activate(workspaces->activeIndex());

    const QList<int> counts = workspaces->windowCounts();
    for (deskbutton *bt : std::as_const(dbuttons))
        bt->setNumDeskWindows(counts.value(bt->desknumber(), 0));
}
