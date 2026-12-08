// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SESSIONAPP_H
#define SESSIONAPP_H

#include <QList>
#include <QObject>
#include <QSettings>

class SupervisedProcess;

class SessionApp : public QObject
{
    Q_OBJECT

public:
    SessionApp();
    ~SessionApp();

    void startSession();
    void stopSession();

private slots:
    void launch_autostart_commands();
    void launch_autostart_xdg();

private:
    void setupActivationEnvironment();
    void startProcess(QString cmd);

    QSettings *settings = nullptr;
    QList<SupervisedProcess *> supervised;
    QString targetMarker;
    QString activationEnvDisplay;
    bool ownsSessionTarget = false;
};
#endif // SESSIONAPP_H
