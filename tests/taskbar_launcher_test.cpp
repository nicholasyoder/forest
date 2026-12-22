// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbar_fakes.h"
#include "test.h"

#include "appindex.h"
#include "launcherentries.h"
#include "taskbarmodel.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QTemporaryDir>

#include <cmath>
#include <limits>
#include <memory>

namespace {

const QString firefox = "application://firefox.desktop";

struct Fixture
{
    QTemporaryDir tmp;
    QString apps = tmp.filePath("applications");
    std::unique_ptr<AppIndex> index;
    std::unique_ptr<TaskbarModel> model;
    PrivateBus bus;
    std::unique_ptr<LauncherEntries> entries;
    QDBusConnection app = bus.connection("app");
    QDBusConnection other = bus.connection("other");
    int changes = 0;
    int markers = 0;

    Fixture()
    {
        QSettings settings("Forest", "Taskbar");
        settings.clear();
        settings.sync();
        writeEntry(apps + "/firefox.desktop");
        writeEntry(apps + "/org.kde.kate.desktop");
        writeEntry(apps + "/com.example.Chat.desktop", "StartupWMClass=chatclient\n");
        writeEntry(apps + "/marker.desktop");
        index = std::make_unique<AppIndex>(QStringList{apps});
        model = std::make_unique<TaskbarModel>(index.get());
        entries = std::make_unique<LauncherEntries>(bus.connection("entries"));
        entries->setModel(model.get());
        QObject::connect(entries.get(), &LauncherEntries::changed, entries.get(), [this] { ++changes; });
    }

    LauncherState state(const QString &key = "firefox.desktop") const { return entries->state(key); }

    // A sender's signals arrive in order, so this waits for all it sent before.
    void sync(const QDBusConnection &sender)
    {
        const int count = ++markers;
        PrivateBus::report(sender, "application://marker.desktop", {{"count", qint64(count)}, {"count-visible", true}});
        EXPECT(waitFor([&] { return state("marker.desktop").count >= count; }), "marker arrived");
        PrivateBus::report(sender, "application://marker.desktop", {{"count-visible", false}});
        EXPECT(waitFor([&] { return state("marker.desktop").count == 0; }), "marker hidden");
    }

    void report(const QVariantMap &properties, const QString &uri = firefox)
    {
        PrivateBus::report(app, uri, properties);
        sync(app);
    }
};

void testPartialUpdates()
{
    Fixture f;
    f.report({{"count", qint64(5)}});
    EXPECT(f.state().count == 0, "count without count-visible is hidden");
    f.report({{"count-visible", true}});
    EXPECT(f.state().count == 5, "count kept from before");
    f.report({{"progress", 0.4}});
    EXPECT(f.state().progress == -1, "hidden progress");
    f.report({{"progress-visible", true}, {"urgent", true}});
    const LauncherState all = f.state();
    EXPECT(all.count == 5 && all.progress == 40 && all.urgent, "everything");
    f.report({{"urgent", false}, {"quicklist", "/menu"}});
    EXPECT(!f.state().urgent && f.state().count == 5 && f.state().progress == 40, "others untouched");
    f.report({{"count-visible", false}, {"progress-visible", false}});
    EXPECT(f.state().count == 0 && f.state().progress == -1, "hidden again");
}

void testValidation()
{
    Fixture f;
    f.report({{"count-visible", true}, {"progress-visible", true}});
    for (const QVariant &count : {QVariant(int(7)), QVariant(uint(8)), QVariant(qulonglong(9))}) {
        f.report({{"count", count}});
        EXPECT(f.state().count == count.toInt(), "other integer types");
    }
    for (const QVariant &count : {QVariant("12"), QVariant(3.0), QVariant(true)})
        f.report({{"count", count}});
    EXPECT(f.state().count == 9, "wrong count types ignored");
    f.report({{"count", std::numeric_limits<qulonglong>::max()}});
    EXPECT(f.state().count > 99 && f.state().count <= 1000000, "huge count clamped");
    f.report({{"count", std::numeric_limits<qlonglong>::min()}});
    EXPECT(f.state().count == 0, "negative count");

    f.report({{"progress", 0.5}});
    for (const QVariant &progress : {QVariant(std::nan("")), QVariant(std::numeric_limits<double>::infinity()),
                                     QVariant(1), QVariant("1")})
        f.report({{"progress", progress}});
    EXPECT(f.state().progress == 50, "bad progress ignored");
    f.report({{"progress", 7.5}});
    EXPECT(f.state().progress == 100, "clamped high");
    f.report({{"progress", -3.0}});
    EXPECT(f.state().progress == 0, "clamped low");
    f.report({{"urgent", "true"}, {"count-visible", 0}});
    EXPECT(!f.state().urgent, "wrong bool types ignored");

    const int before = f.changes;
    for (const QString &uri : {QString(), QString("firefox.desktop"), QString("file:///firefox.desktop"),
                               QString("application://"), QString("application://.desktop"),
                               QString("application://a/firefox.desktop"), "application://" + QString(100000, 'x')})
        PrivateBus::report(f.app, uri, {{"urgent", true}});
    const auto send = [&](const QString &interface, const QString &name, const QVariantList &arguments) {
        QDBusMessage signal = QDBusMessage::createSignal("/", interface, name);
        signal.setArguments(arguments);
        f.app.send(signal);
    };
    const QString interface = "com.canonical.Unity.LauncherEntry";
    const QVariantMap urgent{{"urgent", true}};
    send(interface, "Update", {});
    send(interface, "Update", {firefox});
    send(interface, "Update", {firefox, "urgent"});
    send(interface, "Update", {1, urgent});
    send(interface, "Other", {firefox, urgent});
    send("com.example.Other", "Update", {firefox, urgent});
    f.sync(f.app);
    EXPECT(!f.state().urgent && f.changes == before + 2, "malformed messages ignored");

    for (int i = 0; i < 40; ++i)
        PrivateBus::report(f.other, QString("application://flood%1").arg(i), urgent);
    PrivateBus::report(f.app, firefox, urgent);
    EXPECT(waitFor([&] { return f.state().urgent && f.state("app:flood0").urgent; }), "arrived");
    int tracked = 0;
    for (int i = 0; i < 40; ++i)
        tracked += f.state(QString("app:flood%1").arg(i)).urgent;
    EXPECT(tracked == 32, "apps per sender bounded");
    PrivateBus::report(f.other, "application://flood0", {{"urgent", false}});
    EXPECT(waitFor([&] { return !f.state("app:flood0").urgent; }), "tracked ones still update");
}

void testSenders()
{
    Fixture f;
    f.report({{"count", qint64(2)}, {"count-visible", true}, {"progress", 0.2}, {"progress-visible", true}});
    PrivateBus::report(f.other, firefox,
                       {{"count", qint64(3)}, {"count-visible", true}, {"progress", 0.8},
                        {"progress-visible", true}, {"urgent", true}});
    f.sync(f.other);
    EXPECT(f.state().count == 5 && f.state().urgent && f.state().progress == 80, "merged");
    f.report({{"progress", 0.3}});
    EXPECT(f.state().progress == 30, "latest progress wins");
    f.report({{"progress-visible", false}, {"count-visible", false}});
    EXPECT(f.state().progress == 80 && f.state().count == 3, "only visible ones count");
    f.report({{"progress-visible", true}, {"count-visible", true}});

    const int before = f.changes;
    PrivateBus::disconnect("other");
    f.other = QDBusConnection("gone");
    EXPECT(waitFor([&] { return !f.state().urgent; }), "a sender's state goes with it");
    EXPECT(f.state().count == 2 && f.state().progress == 30 && f.changes > before, "the other stays");

    // Gone before we could start watching it.
    {
        QDBusConnection brief = f.bus.connection("brief");
        PrivateBus::report(brief, firefox, {{"urgent", true}});
    }
    PrivateBus::disconnect("brief");
    f.sync(f.app);
    EXPECT(waitFor([&] { return !f.state().urgent; }), "a short-lived sender leaves nothing");
}

void testKeys()
{
    Fixture f;
    const QVariantMap urgent{{"urgent", true}};
    f.report(urgent, "application://firefox");
    EXPECT(f.state().urgent, "no suffix");
    f.report(urgent, "application://kate.desktop");
    EXPECT(f.state("org.kde.kate.desktop").urgent, "reverse DNS name");
    f.report(urgent, "application://chatclient.desktop");
    EXPECT(f.state("com.example.Chat.desktop").urgent, "StartupWMClass");

    f.report(urgent, "application://own-tool.desktop");
    EXPECT(f.state("app:own-tool").urgent, "unmatched, as its windows are");
    const QString path = f.tmp.filePath("own/own-tool.desktop");
    writeEntry(path);
    f.model->pin(path);
    EXPECT(f.state(path).urgent && !f.state("app:own-tool").urgent, "follows a path pin");
    f.model->unpin(path);
    EXPECT(f.state("app:own-tool").urgent, "and back");

    f.report(urgent, "application://later.desktop");
    const int before = f.changes;
    writeEntry(f.apps + "/org.example.Later.desktop");
    EXPECT(waitFor([&] { return f.state("org.example.Later.desktop").urgent; }) && f.changes > before,
           "re-resolved when installed apps change");

    // The host drops the model with its app index, then makes another.
    f.model.reset();
    f.model = std::make_unique<TaskbarModel>(f.index.get());
    f.entries->setModel(f.model.get());
    EXPECT(f.state().urgent, "state outlives the model");
}

void testName()
{
    Fixture f;
    const QString name = "com.canonical.Unity";
    const auto owner = [&] { return f.app.interface()->serviceOwner(name).value(); };
    const QString ours = QDBusConnection("entries").baseService();
    EXPECT(owner().isEmpty(), "not owned yet");
    f.entries->acquireName();
    EXPECT(waitFor([&] { return owner() == ours; }), "owned");
    f.entries->releaseName();
    EXPECT(waitFor([&] { return owner().isEmpty(); }), "released");

    EXPECT(f.other.registerService(name), "someone else's");
    f.entries->acquireName();
    f.report({{"urgent", true}});
    EXPECT(owner() == f.other.baseService() && f.state().urgent, "listens all the same");
    f.other.unregisterService(name);
    EXPECT(waitFor([&] { return owner() == ours; }), "takes over when they leave");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", home.filePath("data").toUtf8());
    qputenv("XDG_DATA_DIRS", home.filePath("none").toUtf8());
    QCoreApplication app(argc, argv);

    testPartialUpdates();
    testValidation();
    testSenders();
    testKeys();
    testName();
    return foresttest::finish("taskbar_launcher_test");
}
