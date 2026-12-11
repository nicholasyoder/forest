// SPDX-License-Identifier: LGPL-3.0-or-later

#include "settingsportal.h"
#include "flogger.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDebug>
#include <QSocketNotifier>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#include <utility>

namespace {

int signalPipe[2] = {-1, -1};

void onTermSignal(int)
{
    const int saved = errno;
    const char b = 0;
    (void)!write(signalPipe[1], &b, 1);
    errno = saved;
}

void installSignalHandlers(QCoreApplication &app)
{
    if (pipe2(signalPipe, O_CLOEXEC | O_NONBLOCK) != 0)
        return;

    auto *notifier = new QSocketNotifier(signalPipe[0], QSocketNotifier::Read, &app);
    QObject::connect(notifier, &QSocketNotifier::activated, &app, [&app] {
        char buf[16];
        while (read(signalPipe[0], buf, sizeof(buf)) > 0) {}
        app.quit();
    });

    struct sigaction sa{};
    sa.sa_handler = onTermSignal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);
}

class BusLifecycleWatcher : public QObject {
    Q_OBJECT
public:
    explicit BusLifecycleWatcher(QString busName, QObject *parent = nullptr)
        : QObject(parent)
        , m_busName(std::move(busName))
    {
    }

public slots:
    void onNameLost(const QString &name) {
        if (name == m_busName) {
            qInfo() << "Lost D-Bus name" << m_busName << "- exiting";
            QCoreApplication::quit();
        }
    }

private:
    QString m_busName;
};

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("xdg-desktop-portal-forest"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Forest Settings portal backend"));
    parser.addHelpOption();
    QCommandLineOption replaceOpt({QStringLiteral("r"), QStringLiteral("replace")},
                                  QStringLiteral("Replace a running instance"));
    parser.addOption(replaceOpt);
    parser.process(app);

    FLogger::install(QStringLiteral("portal"));
    installSignalHandlers(app);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCritical() << "Failed to connect to session D-Bus:" << bus.lastError().message();
        return 1;
    }

    SettingsPortal portal;
    // Register object before claiming the bus name so early activation calls never race.
    constexpr QDBusConnection::RegisterOptions exportOpts =
        QDBusConnection::ExportScriptableSlots
        | QDBusConnection::ExportScriptableSignals
        | QDBusConnection::ExportScriptableProperties;
    if (!bus.registerObject(QLatin1String(SettingsPortal::kObjectPath), &portal, exportOpts)) {
        qCritical() << "Failed to register" << SettingsPortal::kObjectPath << ":" << bus.lastError().message();
        return 1;
    }

    const QString busName = QLatin1String(SettingsPortal::kBusName);
    const auto queueOpt = parser.isSet(replaceOpt)
        ? QDBusConnectionInterface::ReplaceExistingService
        : QDBusConnectionInterface::DontQueueService;
    const auto reply = bus.interface()->registerService(
        busName, queueOpt, QDBusConnectionInterface::AllowReplacement);
    if (!reply.isValid() || reply.value() != QDBusConnectionInterface::ServiceRegistered) {
        qCritical() << "Failed to register D-Bus service" << busName << ":"
                    << (reply.isValid() ? QStringLiteral("already owned") : reply.error().message());
        return 1;
    }

    BusLifecycleWatcher watcher(busName);
    bus.connect(QStringLiteral("org.freedesktop.DBus"),
                QStringLiteral("/org/freedesktop/DBus"),
                QStringLiteral("org.freedesktop.DBus"),
                QStringLiteral("NameLost"),
                &watcher, SLOT(onNameLost(QString)));
    bus.connect({},
                QStringLiteral("/org/freedesktop/DBus/Local"),
                QStringLiteral("org.freedesktop.DBus.Local"),
                QStringLiteral("Disconnected"),
                &app, SLOT(quit()));

    return app.exec();
}

#include "main.moc"
