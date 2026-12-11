// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "portal/settingsportal.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>

#include <cmath>
#include <functional>

namespace {

bool approx(double a, double b)
{
    return std::abs(a - b) < 1e-9;
}

void writeFile(const QString &path, const char *text)
{
    EXPECT(QDir().mkpath(QFileInfo(path).absolutePath()), "mkpath for fixture");
    QFile f(path);
    EXPECT(f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text), "open fixture");
    QTextStream(&f) << text;
}

void buildThemeFixture(const QString &dir)
{
    writeFile(dir + "/base/theme.conf",
              "[General]\nname=Base\nhidden=true\n");
    writeFile(dir + "/base-dark/theme.conf",
              "[General]\nname=Base Dark\nhidden=true\ncolor_scheme=dark\n\n"
              "[Palette]\nwindow=#1e1e1e\nhighlight=#64aa64\n");
    writeFile(dir + "/base-light/theme.conf",
              "[General]\nname=Base Light\nhidden=true\ncolor_scheme=light\n\n"
              "[Palette]\nwindow=#ebebeb\nhighlight=#64aa64\n");
    writeFile(dir + "/Round-Dark/theme.conf",
              "[General]\nname=Round Dark\nparent_themes=base,base-dark\n");
    writeFile(dir + "/Round-Light/theme.conf",
              "[General]\nname=Round Light\nparent_themes=base,base-light\n");
}

QDBusMessage callAsync(QDBusConnection &bus, const QDBusMessage &msg)
{
    QEventLoop loop;
    QDBusPendingCall pending = bus.asyncCall(msg, 3000);
    QDBusPendingCallWatcher watcher(pending);
    QObject::connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
    if (!watcher.isFinished())
        loop.exec();
    return pending.reply();
}

struct ChangedEvent {
    QString ns;
    QString key;
    QVariant value;
};

class SignalRecorder : public QObject {
    Q_OBJECT
public:
    QList<ChangedEvent> events;

public slots:
    void onSettingChanged(const QString &ns, const QString &key, const QDBusVariant &value) {
        events.append({ns, key, value.variant()});
    }
};

void waitUntil(const std::function<bool()> &pred, int timeoutMs = 2000)
{
    QElapsedTimer timer;
    timer.start();
    while (!pred() && timer.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

bool unpackAccent(const QVariant &v, PortalAccentColor &out)
{
    if (v.canConvert<PortalAccentColor>()) {
        out = v.value<PortalAccentColor>();
        return true;
    }
    if (v.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = v.value<QDBusArgument>();
        if (arg.currentSignature() != QLatin1String("(ddd)"))
            return false;
        arg >> out;
        return true;
    }
    return false;
}

void testNamespaceMatching()
{
    const QString ns = QLatin1String(SettingsPortal::kAppearanceNamespace);

    EXPECT(SettingsPortal::namespaceMatches(ns, {}), "empty list matches all");
    EXPECT(SettingsPortal::namespaceMatches(ns, {QString()}), "empty string matches all");
    EXPECT(SettingsPortal::namespaceMatches(ns, {"org.other", QString()}), "list containing empty string matches all");
    EXPECT(SettingsPortal::namespaceMatches(ns, {"*"}), "bare wildcard matches all");
    EXPECT(SettingsPortal::namespaceMatches(ns, {"org.*"}), "org.* matches org.freedesktop.appearance");
    EXPECT(SettingsPortal::namespaceMatches(ns, {"org.freedesktop.*"}), "org.freedesktop.* matches");
    EXPECT(SettingsPortal::namespaceMatches(ns, {"org.freedesktop.appear*"}), "trailing partial wildcard matches");
    EXPECT(SettingsPortal::namespaceMatches(ns, {ns}), "exact namespace matches");
    EXPECT(!SettingsPortal::namespaceMatches(ns, {"does-not-exist"}), "unrelated namespace rejected");
    EXPECT(!SettingsPortal::namespaceMatches(ns, {"org."}), "trailing dot without wildcard rejected");
    EXPECT(!SettingsPortal::namespaceMatches(ns, {"org.f.*"}), "mismatched segment prefix rejected");
    EXPECT(!SettingsPortal::namespaceMatches(ns, {"org.freedesktop.appearance.*"}), "deeper child wildcard rejected");
    EXPECT(!SettingsPortal::namespaceMatches(ns, {"org.*.appearance"}), "mid-string wildcard rejected");
}

void testDBusWireProtocol(const QString &themeDir)
{
    const QString dbusDaemon = QStandardPaths::findExecutable(QStringLiteral("dbus-daemon"));
    if (dbusDaemon.isEmpty()) {
        std::fprintf(stderr, "SKIP: dbus-daemon not found; skipping live D-Bus wire tests\n");
        return;
    }

    QProcess daemon;
    daemon.start(dbusDaemon, {
        QStringLiteral("--session"),
        QStringLiteral("--nofork"),
        QStringLiteral("--print-address=1"),
    });
    EXPECT(daemon.waitForStarted(3000), "dbus-daemon started");
    if (daemon.state() != QProcess::Running)
        return;

    QString address;
    QElapsedTimer addrTimer;
    addrTimer.start();
    while (address.isEmpty() && addrTimer.elapsed() < 3000) {
        daemon.waitForReadyRead(100);
        const QByteArray line = daemon.readLine().trimmed();
        if (!line.isEmpty())
            address = QString::fromUtf8(line);
    }
    EXPECT(!address.isEmpty(), "dbus-daemon printed bus address");
    if (address.isEmpty()) {
        daemon.kill();
        daemon.waitForFinished(1000);
        return;
    }

    {
        QDBusConnection server = QDBusConnection::connectToBus(address, QStringLiteral("portal_server"));
        QDBusConnection client = QDBusConnection::connectToBus(address, QStringLiteral("portal_client"));
        EXPECT(server.isConnected() && client.isConnected(), "server and client connected to private bus");

        QTemporaryDir cfgRoot;
        EXPECT(cfgRoot.isValid(), "config temp dir created");
        // Start with nonexistent Forest/ dir to exercise parent-dir watching and default fallback.
        const QString confPath = cfgRoot.path() + QStringLiteral("/Forest/Forest.conf");

        SettingsPortal portal(confPath, themeDir);
        constexpr QDBusConnection::RegisterOptions exportOpts =
            QDBusConnection::ExportScriptableSlots
            | QDBusConnection::ExportScriptableSignals
            | QDBusConnection::ExportScriptableProperties;
        EXPECT(server.registerObject(QLatin1String(SettingsPortal::kObjectPath), &portal, exportOpts),
               "registered portal object");
        EXPECT(server.registerService(QLatin1String(SettingsPortal::kBusName)),
               "registered portal service");

        const QString dest = QLatin1String(SettingsPortal::kBusName);
        const QString path = QLatin1String(SettingsPortal::kObjectPath);
        const QString iface = QStringLiteral("org.freedesktop.impl.portal.Settings");
        const QString ns = QLatin1String(SettingsPortal::kAppearanceNamespace);

        // Properties: only `version` == 1u exported (no leaked QObject properties).
        {
            QDBusMessage msg = QDBusMessage::createMethodCall(
                dest, path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
            msg << iface;
            const QDBusMessage reply = callAsync(client, msg);
            EXPECT(reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1,
                   "Properties.GetAll succeeded");
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1) {
                const QVariantMap props = qdbus_cast<QVariantMap>(reply.arguments().at(0));
                EXPECT(props.size() == 1 && props.contains(QStringLiteral("version")),
                       "only version property exported");
                EXPECT(props.value(QStringLiteral("version")).metaType().id() == QMetaType::UInt
                       && props.value(QStringLiteral("version")).toUInt() == 1u,
                       "version property is uint32 1");
            }
        }

        // ReadAll([]) returns default Round-Dark values with exact wire types.
        {
            QDBusMessage msg = QDBusMessage::createMethodCall(dest, path, iface, QStringLiteral("ReadAll"));
            msg << QStringList{};
            const QDBusMessage reply = callAsync(client, msg);
            EXPECT(reply.type() == QDBusMessage::ReplyMessage && reply.signature() == QLatin1String("a{sa{sv}}"),
                   "ReadAll([]) returns a{sa{sv}}");
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1) {
                const PortalSettingsMap all = qdbus_cast<PortalSettingsMap>(reply.arguments().at(0));
                EXPECT(all.size() == 1 && all.contains(ns), "ReadAll([]) contains org.freedesktop.appearance");
                const QVariantMap entries = all.value(ns);
                EXPECT(entries.value(QStringLiteral("color-scheme")).metaType().id() == QMetaType::UInt
                       && entries.value(QStringLiteral("color-scheme")).toUInt() == 1u,
                       "default color-scheme is uint32 1 (dark)");
                EXPECT(entries.value(QStringLiteral("contrast")).metaType().id() == QMetaType::UInt
                       && entries.value(QStringLiteral("contrast")).toUInt() == 0u,
                       "default contrast is uint32 0");
                PortalAccentColor ac;
                EXPECT(unpackAccent(entries.value(QStringLiteral("accent-color")), ac),
                       "accent-color unpacked as (ddd)");
                EXPECT(approx(ac.r, 0x64 / 255.0) && approx(ac.g, 0xaa / 255.0) && approx(ac.b, 0x64 / 255.0),
                       "default accent-color matches theme #64aa64");
            }
        }

        // ReadAll(["org.example"]) returns empty dict.
        {
            QDBusMessage msg = QDBusMessage::createMethodCall(dest, path, iface, QStringLiteral("ReadAll"));
            msg << QStringList{QStringLiteral("org.example")};
            const QDBusMessage reply = callAsync(client, msg);
            EXPECT(reply.type() == QDBusMessage::ReplyMessage, "ReadAll non-matching succeeded");
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1) {
                const PortalSettingsMap all = qdbus_cast<PortalSettingsMap>(reply.arguments().at(0));
                EXPECT(all.isEmpty(), "ReadAll non-matching returns empty map");
            }
        }

        // Read single keys (single variant layer `v`).
        {
            QDBusMessage msg = QDBusMessage::createMethodCall(dest, path, iface, QStringLiteral("Read"));
            msg << ns << QStringLiteral("accent-color");
            const QDBusMessage reply = callAsync(client, msg);
            EXPECT(reply.type() == QDBusMessage::ReplyMessage && reply.signature() == QLatin1String("v"),
                   "Read accent-color returns single variant v");
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1) {
                const QDBusVariant dv = reply.arguments().at(0).value<QDBusVariant>();
                PortalAccentColor ac;
                EXPECT(unpackAccent(dv.variant(), ac) && approx(ac.r, 0x64 / 255.0),
                       "Read accent-color contains (ddd) matching theme");
            }
        }

        // Read unknown namespace and unknown key return org.freedesktop.portal.Error.NotFound.
        for (const auto &[badNs, badKey] : QList<QPair<QString, QString>>{
                 {ns, QStringLiteral("unknown-key")},
                 {QStringLiteral("org.gnome.desktop.interface"), QStringLiteral("font-name")},
             }) {
            QDBusMessage msg = QDBusMessage::createMethodCall(dest, path, iface, QStringLiteral("Read"));
            msg << badNs << badKey;
            const QDBusMessage reply = callAsync(client, msg);
            EXPECT(reply.type() == QDBusMessage::ErrorMessage
                   && reply.errorName() == QLatin1String("org.freedesktop.portal.Error.NotFound"),
                   "unknown Read returns org.freedesktop.portal.Error.NotFound");
        }

        // Subscribe to SettingChanged and test live file-watching updates.
        SignalRecorder recorder;
        EXPECT(client.connect(dest, path, iface, QStringLiteral("SettingChanged"),
                              &recorder, SLOT(onSettingChanged(QString,QString,QDBusVariant))),
               "connected to SettingChanged");

        // Create Forest/Forest.conf with light theme, custom RGB accent, and high contrast.
        {
            QSettings conf(confPath, QSettings::IniFormat);
            conf.setValue(QStringLiteral("theme"), QStringLiteral("Round-Light"));
            conf.setValue(QStringLiteral("accent_color"), QStringLiteral("#ff3366"));
            conf.setValue(QStringLiteral("high_contrast"), true);
            conf.sync();
        }
        waitUntil([&] { return recorder.events.size() >= 3; });
        EXPECT(recorder.events.size() == 3, "creating Forest.conf emits 3 SettingChanged signals");
        bool sawScheme = false, sawAccent = false, sawContrast = false;
        for (const ChangedEvent &ev : recorder.events) {
            EXPECT(ev.ns == ns, "SettingChanged namespace is org.freedesktop.appearance");
            if (ev.key == QLatin1String("color-scheme")) {
                sawScheme = (ev.value.metaType().id() == QMetaType::UInt && ev.value.toUInt() == 2u);
            } else if (ev.key == QLatin1String("accent-color")) {
                PortalAccentColor ac;
                sawAccent = unpackAccent(ev.value, ac)
                    && approx(ac.r, 1.0) && approx(ac.g, 0x33 / 255.0) && approx(ac.b, 0x66 / 255.0);
            } else if (ev.key == QLatin1String("contrast")) {
                sawContrast = (ev.value.metaType().id() == QMetaType::UInt && ev.value.toUInt() == 1u);
            }
        }
        EXPECT(sawScheme && sawAccent && sawContrast, "all 3 SettingChanged payloads match new values");

        // Unrelated config edit emits zero signals.
        recorder.events.clear();
        {
            QSettings conf(confPath, QSettings::IniFormat);
            conf.setValue(QStringLiteral("icon_theme"), QStringLiteral("Papirus-Light"));
            conf.sync();
        }
        waitUntil([&] { return !recorder.events.isEmpty(); }, 200);
        EXPECT(recorder.events.isEmpty(), "unrelated Forest.conf key emits no SettingChanged");

        // Removing accent_color reverts only accent-color to theme default.
        {
            QSettings conf(confPath, QSettings::IniFormat);
            conf.remove(QStringLiteral("accent_color"));
            conf.sync();
        }
        waitUntil([&] { return !recorder.events.isEmpty(); });
        EXPECT(recorder.events.size() == 1 && recorder.events.first().key == QLatin1String("accent-color"),
               "removing accent_color emits only accent-color SettingChanged");
        if (!recorder.events.isEmpty()) {
            PortalAccentColor ac;
            EXPECT(unpackAccent(recorder.events.first().value, ac)
                   && approx(ac.r, 0x64 / 255.0) && approx(ac.g, 0xaa / 255.0) && approx(ac.b, 0x64 / 255.0),
                   "reverted accent-color matches theme #64aa64");
        }

        // Unknown theme without accent_color transitions color-scheme -> 0 and accent -> out-of-range.
        recorder.events.clear();
        {
            QSettings conf(confPath, QSettings::IniFormat);
            conf.setValue(QStringLiteral("theme"), QStringLiteral("DoesNotExist"));
            conf.sync();
        }
        waitUntil([&] { return recorder.events.size() >= 2; });
        EXPECT(recorder.events.size() == 2, "unknown theme emits color-scheme and unset accent-color");
        bool sawUnsetAccent = false;
        for (const ChangedEvent &ev : recorder.events) {
            if (ev.key == QLatin1String("accent-color")) {
                PortalAccentColor ac;
                sawUnsetAccent = unpackAccent(ev.value, ac) && ac.r < 0.0 && ac.g < 0.0 && ac.b < 0.0;
            }
        }
        EXPECT(sawUnsetAccent, "missing accent emits out-of-range RGB (-1, -1, -1)");

        QDBusMessage readUnset = QDBusMessage::createMethodCall(dest, path, iface, QStringLiteral("Read"));
        readUnset << ns << QStringLiteral("accent-color");
        const QDBusMessage unsetReply = callAsync(client, readUnset);
        EXPECT(unsetReply.type() == QDBusMessage::ErrorMessage
               && unsetReply.errorName() == QLatin1String("org.freedesktop.portal.Error.NotFound"),
               "Read accent-color returns NotFound when no accent is available");
    }

    QDBusConnection::disconnectFromBus(QStringLiteral("portal_client"));
    QDBusConnection::disconnectFromBus(QStringLiteral("portal_server"));

    daemon.terminate();
    if (!daemon.waitForFinished(2000)) {
        daemon.kill();
        daemon.waitForFinished(1000);
    }
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QTemporaryDir themeRoot;
    EXPECT(themeRoot.isValid(), "theme temp dir created");
    buildThemeFixture(themeRoot.path());

    testNamespaceMatching();
    testDBusWireProtocol(themeRoot.path());

    return foresttest::finish("settings_portal");
}

#include "settings_portal_test.moc"
