// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbar_fakes.h"
#include "test.h"

#include "appindex.h"
#include "taskbarconfig.h"
#include "taskbarmodel.h"
#include "taskbarview.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>

#include <memory>
#include <utility>

namespace {

QString configPath()
{
    return QSettings(QStringLiteral("Forest"), QStringLiteral("Taskbar")).fileName();
}

QStringList savedPins()
{
    // Read independently of QSettings' in-process cache of the real path.
    QTemporaryDir tmp;
    QFile::copy(configPath(), tmp.filePath("copy.conf"));
    QSettings settings(tmp.filePath("copy.conf"), QSettings::IniFormat);
    return taskbarconfig::readPins(settings);
}

// As another process would: replaces the file without going through QSettings.
void writePinsExternally(const QStringList &pins)
{
    QThread::msleep(20); // QSettings only rereads on a new mtime or size
    QSaveFile file(configPath());
    EXPECT(file.open(QIODevice::WriteOnly), "config writable");
    file.write("[pins]\n");
    for (int i = 0; i < pins.size(); ++i)
        file.write(QStringLiteral("%1\\app=%2\n").arg(i + 1).arg(pins.at(i)).toUtf8());
    file.write("size=" + QByteArray::number(pins.size()) + '\n');
    EXPECT(file.commit(), "config replaced");
}

// Apps a, b, c and d; no pins to start with.
struct Fixture
{
    QTemporaryDir tmp;
    QString apps = tmp.filePath("applications");
    std::unique_ptr<AppIndex> index;
    std::unique_ptr<TaskbarModel> model;

    Fixture()
    {
        QFile::remove(configPath());
        for (const char *id : {"a", "b", "c", "d"})
            writeEntry(apps + '/' + id + ".desktop");
        index = std::make_unique<AppIndex>(QStringList{apps});
        model = std::make_unique<TaskbarModel>(index.get());
    }

    std::unique_ptr<FakeWindow> open(const QString &appId, FakeWindow *parent = nullptr)
    {
        auto window = std::make_unique<FakeWindow>(appId, parent);
        model->addWindow(window.get());
        return window;
    }

    QString key(const std::unique_ptr<FakeWindow> &window) const
    {
        for (const TaskbarModel::Window &w : model->windows()) {
            if (w.window == window.get())
                return w.key;
        }
        return {};
    }
};

bool isHere(TaskbarWindow *window)
{
    return static_cast<FakeWindow *>(window)->here;
}

// A view plus a copy of its groups kept up to date from the signals alone.
struct Watched
{
    TaskbarView view;
    QList<TaskbarGroup> mirror;
    QStringList log;

    explicit Watched(TaskbarModel *model) : view(model, isHere), mirror(view.groups())
    {
        QObject::connect(&view, &TaskbarView::groupInserted, &view, [this](int i) {
            mirror.insert(i, view.groups().at(i));
            log << "+" + mirror.at(i).key;
        });
        QObject::connect(&view, &TaskbarView::groupRemoved, &view, [this](int i) {
            log << "-" + mirror.takeAt(i).key;
        });
        QObject::connect(&view, &TaskbarView::groupMoved, &view, [this](int from, int to) {
            mirror.move(from, to);
            log << ">" + mirror.at(to).key;
        });
        QObject::connect(&view, &TaskbarView::groupChanged, &view, [this](int i) {
            mirror[i] = view.groups().at(i);
            log << "~" + mirror.at(i).key;
        });
    }

    void move(int from, int to)
    {
        view.previewMove(view.groups().value(from).key, to);
        view.finishMove(true);
    }

    QStringList takeLog() { return std::exchange(log, {}); }

    QStringList keys()
    {
        EXPECT(mirror == view.groups(), "signals describe every change");
        QStringList keys;
        for (const TaskbarGroup &group : view.groups())
            keys << group.key;
        return keys;
    }

    TaskbarGroup group(const QString &key)
    {
        EXPECT(mirror == view.groups(), "signals describe every change");
        for (const TaskbarGroup &group : view.groups()) {
            if (group.key == key)
                return group;
        }
        return {};
    }

    int buttons(const QString &key) { return int(group(key).windows.size()); }
};

void testKeying()
{
    Fixture f;
    const auto a1 = f.open("a");
    const auto unknown = f.open("mystery");
    const auto a2 = f.open("A");
    EXPECT(f.key(a1) == "a.desktop" && f.key(a2) == "a.desktop", "matched windows share the desktop ID");
    EXPECT(f.key(unknown) == "app:mystery", "unmatched window keyed by app_id");
    EXPECT(f.model->desktopFile("a.desktop").isValid(), "desktop file for a matched app");
    EXPECT(!f.model->desktopFile("app:mystery").isValid(), "no desktop file for an unmatched window");

    auto late = std::make_unique<FakeWindow>("b");
    late->setReady(false);
    f.model->addWindow(late.get());
    EXPECT(f.model->windows().size() == 3, "window left out until ready");
    late->setReady(true);
    EXPECT(f.model->windows().size() == 4 && f.key(late) == "b.desktop", "window added once ready");

    late->close();
    EXPECT(f.model->windows().size() == 3, "closed window dropped");
    late->setActivated(true);
    EXPECT(f.model->windows().size() == 3, "closed window stays dropped");
    late.reset();

    Watched w(f.model.get());
    auto gone = f.open("c");
    gone.reset();
    EXPECT(f.model->windows().size() == 3 && !w.keys().contains("c.desktop"), "destroyed window dropped");
}

void testRegroupOnAppId()
{
    Fixture f;
    Watched w(f.model.get());
    const auto a = f.open("a");
    const auto x = f.open("x");
    const auto b = f.open("b");
    x->setAppId("c");
    EXPECT(w.keys() == QStringList({"a.desktop", "c.desktop", "b.desktop"}), "renamed app keeps its place");
    x->setAppId("a");
    EXPECT(w.keys() == QStringList({"a.desktop", "b.desktop"}) && w.buttons("a.desktop") == 2,
           "window joins an existing group");
    x->setAppId("d");
    EXPECT(w.keys() == QStringList({"a.desktop", "b.desktop", "d.desktop"}), "window splits off to the end");
}

void testRegroupOnIndexChange()
{
    Fixture f;
    Watched w(f.model.get());
    const auto n1 = f.open("new");
    const auto a = f.open("a");
    const auto n2 = f.open("new");
    EXPECT(w.keys() == QStringList({"app:new", "a.desktop"}), "unmatched before install");

    writeEntry(f.apps + "/new.desktop");
    EXPECT(waitFor([&] { return f.key(n1) == "new.desktop"; }), "regrouped after install");
    EXPECT(w.keys() == QStringList({"new.desktop", "a.desktop"}) && w.buttons("new.desktop") == 2,
           "installed app keeps its place");

    QFile::remove(f.apps + "/new.desktop");
    EXPECT(waitFor([&] { return f.key(n1) == "app:new"; }), "regrouped after uninstall");
}

void testMru()
{
    Fixture f;
    Watched w(f.model.get());
    const auto a1 = f.open("a");
    const auto a2 = f.open("a");
    EXPECT(w.group("a.desktop").mruWindow == a2.get(), "newest window until one is activated");
    a1->setActivated(true);
    EXPECT(w.group("a.desktop").mruWindow == a1.get() && w.group("a.desktop").isActive(), "activated is MRU");
    a1->setActivated(false);
    EXPECT(w.group("a.desktop").mruWindow == a1.get() && !w.group("a.desktop").isActive(),
           "still MRU once deactivated");
    a2->setActivated(true);
    // Overlapping activation: a repeated `done` isn't a new use.
    a1->setActivated(true);
    a2->setMinimized(false);
    EXPECT(w.group("a.desktop").mruWindow == a1.get(), "only transitions count");
    const auto a3 = f.open("a");
    EXPECT(w.group("a.desktop").mruWindow == a1.get(), "background window isn't MRU");
    a1->close();
    EXPECT(w.group("a.desktop").mruWindow == a2.get(), "falls back to the previous one");
}

void testPins()
{
    Fixture f;
    Watched w(f.model.get());
    EXPECT(f.model->pin("a.desktop") && f.model->pin("b.desktop") && f.model->pin("c.desktop"), "pinned");
    EXPECT(f.model->pin("a.desktop"), "pinning again is fine");
    EXPECT(!f.model->pin("nope.desktop") && !f.model->pin("app:x") && !f.model->pin("")
               && !f.model->pin("/nope.desktop"), "unknown apps can't be pinned");
    const QStringList abc{"a.desktop", "b.desktop", "c.desktop"};
    EXPECT(savedPins() == abc && w.keys() == abc, "pins saved and shown in order");
    EXPECT(w.group("a.desktop").pinned && !w.group("a.desktop").isRunning()
               && !w.group("a.desktop").mruWindow, "pin with no windows");
    {
        TaskbarModel other(f.index.get());
        EXPECT(other.appKeys() == abc, "pins round-trip");
    }

    f.model->unpin("b.desktop");
    EXPECT(savedPins() == QStringList({"a.desktop", "c.desktop"}) && w.keys() == savedPins(), "unpinned");

    writePinsExternally({"c.desktop", "d.desktop"});
    EXPECT(waitFor([&] { return w.keys() == QStringList({"c.desktop", "d.desktop"}); }), "external change picked up");

    // Without waiting for the watcher: a change must build on what's on disk.
    writePinsExternally({"d.desktop", "c.desktop", "b.desktop"});
    f.model->pin("a.desktop");
    EXPECT(savedPins() == QStringList({"d.desktop", "c.desktop", "b.desktop", "a.desktop"}),
           "external change not overwritten");

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Taskbar"));
    settings.setValue(taskbarconfig::elsewhere, taskbarconfig::elsewhere_pins);
    settings.sync();
    f.model->unpin("a.desktop");
    settings.sync();
    EXPECT(settings.value(taskbarconfig::elsewhere).toString() == taskbarconfig::elsewhere_pins, "other settings left alone");
}

void testMissingPins()
{
    Fixture f;
    writePinsExternally({"a.desktop", "gone.desktop", "/nowhere/x.desktop", "junk", "b.desktop"});
    f.model->reloadPins();
    Watched w(f.model.get());
    EXPECT(w.keys() == QStringList({"a.desktop", "b.desktop"}), "missing apps not shown");
    const auto gone = f.open("gone");
    EXPECT(f.key(gone) == "app:gone" && !w.group("app:gone").pinned, "their windows are ordinary ones");

    w.move(0, 1);
    EXPECT(w.keys().mid(0, 2) == QStringList({"b.desktop", "a.desktop"}), "moved past missing pins");
    EXPECT(savedPins() == QStringList({"gone.desktop", "/nowhere/x.desktop", "junk", "b.desktop", "a.desktop"}),
           "missing pins kept in the config");

    writeEntry(f.apps + "/gone.desktop");
    EXPECT(waitFor([&] { return w.group("gone.desktop").isRunning(); }), "pin returns when installed");
    EXPECT(w.keys() == QStringList({"gone.desktop", "b.desktop", "a.desktop"}), "in its old place");
    QFile::remove(f.apps + "/gone.desktop");
    EXPECT(waitFor([&] { return !w.keys().contains("gone.desktop"); }), "pin hidden when uninstalled");
    EXPECT(savedPins().contains("gone.desktop"), "uninstalled pin kept");
}

void testPathPins()
{
    Fixture f;
    Watched w(f.model.get());
    const QString byName = f.tmp.filePath("other/tool.desktop");
    const QString byClass = f.tmp.filePath("other/classy.desktop");
    const QString byCommand = f.tmp.filePath("other/launcher.desktop");
    const QString copyOfA = f.tmp.filePath("other/a.desktop");
    writeEntry(byName);
    writeEntry(byClass, "StartupWMClass=Some Class\n");
    writeEntry(byCommand, {}, "/opt/x/prog --flag");
    writeEntry(copyOfA);

    const auto tool = f.open("tool");
    EXPECT(f.key(tool) == "app:tool", "unmatched before pinning");
    EXPECT(f.model->pin(byName) && f.model->pin(byClass) && f.model->pin(byCommand), "path pins");
    EXPECT(savedPins() == QStringList({byName, byClass, byCommand}), "saved as paths");
    EXPECT(f.key(tool) == byName && w.group(byName).pinned && w.buttons(byName) == 1, "matched by file name");
    const auto classy = f.open("some class");
    const auto prog = f.open("prog");
    EXPECT(f.key(classy) == byClass, "matched by StartupWMClass");
    EXPECT(f.key(prog) == byCommand, "matched by command");
    EXPECT(f.model->desktopFile(byName).fileName() == byName, "desktop file for a path pin");

    const auto a = f.open("a");
    EXPECT(f.key(a) == "a.desktop", "installed app without a pin");
    f.model->pin(copyOfA);
    EXPECT(f.key(a) == copyOfA, "a pinned copy beats the unpinned installed app");
    f.model->pin("a.desktop");
    EXPECT(f.key(a) == "a.desktop", "a pinned installed app beats the copy");

    QFile::remove(byName);
    EXPECT(waitFor([&] { return f.key(tool) == "app:tool"; }), "path pin dropped when its file goes");
    EXPECT(!w.keys().contains(byName) && savedPins().contains(byName), "but kept in the config");
    f.model->unpin(byClass);
    EXPECT(f.key(classy) == "app:some class", "unmatched again after unpinning");
}

void testPinInstalledPath()
{
    Fixture f;
    // XdgDesktopFile::id() goes by the XDG dirs, which main() points into the temp dir.
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/applications";
    writeEntry(dir + "/sub/real.desktop");
    AppIndex index(QStringList{dir});
    TaskbarModel model(&index);
    EXPECT(model.pin(dir + "/sub/real.desktop"), "installed path pinned");
    EXPECT(savedPins() == QStringList({"sub-real.desktop"}), "saved as its desktop ID");
    const QString link = f.tmp.filePath("real-link.desktop");
    QFile::link(dir + "/sub/real.desktop", link);
    EXPECT(model.pin(link) && savedPins() == QStringList({"sub-real.desktop"}), "symlink resolves to the ID");
}

void testOrdering()
{
    Fixture f;
    Watched w(f.model.get());
    const auto x = f.open("x");
    const auto c = f.open("c");
    const auto x2 = f.open("x");
    f.model->pin("b.desktop");
    f.model->pin("a.desktop");
    EXPECT(w.keys() == QStringList({"b.desktop", "a.desktop", "app:x", "c.desktop"}), "pins, then opening order");
    x->close();
    EXPECT(w.keys() == QStringList({"b.desktop", "a.desktop", "app:x", "c.desktop"}),
           "app keeps its place while a window is left");
    f.model->pin("c.desktop");
    EXPECT(w.keys() == QStringList({"b.desktop", "a.desktop", "c.desktop", "app:x"}), "pinned to the end of the pins");
    f.model->unpin("c.desktop");
    EXPECT(w.keys() == QStringList({"b.desktop", "a.desktop", "app:x", "c.desktop"}), "unpinned to its own place");

    w.takeLog();
    c->setActivated(true);
    EXPECT(w.takeLog() == QStringList({"~c.desktop"}), "only the affected group changes");
    emit c->changed();
    w.view.refresh();
    EXPECT(w.takeLog().isEmpty(), "no signals without a change");
    x2->close();
    EXPECT(w.takeLog() == QStringList({"-app:x"}), "removal only");
    const auto d = f.open("d");
    EXPECT(w.takeLog() == QStringList({"+d.desktop"}), "insertion only");

    // A slot that changes the model again mid-update.
    QObject::connect(&w.view, &TaskbarView::groupRemoved, &w.view, [&] { f.model->unpin("b.desktop"); });
    d->close();
    EXPECT(w.keys() == QStringList({"a.desktop", "c.desktop"}), "nested change applied");
}

void testWorkspaces()
{
    Fixture f;
    Watched w(f.model.get());
    f.model->pin("a.desktop");
    const auto a1 = f.open("a");
    const auto a2 = f.open("a");
    const auto a3 = f.open("a");
    const auto b = f.open("b");
    a2->setActivated(true);
    a2->setActivated(false);
    const auto setHere = [&](bool a1Here, bool othersHere) {
        a1->here = a1Here;
        a2->here = a3->here = b->here = othersHere;
        w.view.refresh();
    };

    setHere(true, false);
    EXPECT(w.keys() == QStringList({"a.desktop"}), "unpinned app elsewhere hidden");
    EXPECT(w.buttons("a.desktop") == 1 && w.group("a.desktop").mruWindow == a1.get(), "only the window here counts");
    setHere(false, false);
    TaskbarGroup a = w.group("a.desktop");
    EXPECT(a.pinned && !a.isRunning() && !a.elsewhere && !a.mruWindow, "ignored: looks not running");

    w.view.setElsewhere(TaskbarView::Elsewhere::OnPins);
    a = w.group("a.desktop");
    EXPECT(a.elsewhere && !a.isRunning() && !a.isActive() && !a.isMinimized(), "elsewhere state");
    EXPECT(a.mruWindow == a2.get(), "MRU window elsewhere");
    EXPECT(w.keys() == QStringList({"a.desktop"}), "unpinned app elsewhere still hidden");
    setHere(true, false);
    a = w.group("a.desktop");
    EXPECT(!a.elsewhere && a.windows.size() == 1 && a.mruWindow == a1.get(), "a window here wins");
    setHere(true, true);
    EXPECT(w.buttons("a.desktop") == 3 && w.buttons("b.desktop") == 1, "everything here");
    a1->setMinimized(true);
    EXPECT(!w.group("a.desktop").isMinimized() && w.group("a.desktop").windows.at(0).minimized, "one minimized");
    a2->setMinimized(true);
    a3->setMinimized(true);
    EXPECT(w.group("a.desktop").isMinimized(), "all minimized");

    TaskbarView second(f.model.get(), [](TaskbarWindow *) { return false; });
    EXPECT(second.groups().size() == 1 && !second.groups().first().isRunning() && w.keys().size() == 2,
           "views filter independently");
}

void testDialogs()
{
    Fixture f;
    Watched w(f.model.get());
    const auto main = f.open("a");
    const auto other = f.open("a");
    other->setActivated(true);
    other->setActivated(false);
    // As a portal's file chooser: a different app_id.
    const auto dialog = f.open("chooser", main.get());
    const auto nested = f.open("chooser", dialog.get());
    EXPECT(w.keys() == QStringList({"a.desktop"}) && w.buttons("a.desktop") == 2, "dialogs get no button");
    nested->setActivated(true);
    TaskbarGroup a = w.group("a.desktop");
    EXPECT(a.windows.at(0).active && !a.windows.at(1).active && a.isActive(), "dialog makes its parent active");
    EXPECT(a.mruWindow == main.get(), "dialog counts as use of its parent");

    main->here = false;
    w.view.refresh();
    EXPECT(w.buttons("a.desktop") == 1 && w.buttons("app:chooser") == 1
               && w.group("app:chooser").windows.first().window == dialog.get(),
           "topmost dialog here stands in for a hidden parent");
    dialog->here = false;
    w.view.refresh();
    EXPECT(w.group("app:chooser").windows.first().window == nested.get(), "then the next one down");
    main->here = true;
    w.view.refresh();
    EXPECT(w.keys() == QStringList({"a.desktop"}), "skips a hidden dialog in between");
    dialog->here = true;

    // All elsewhere, with the pin shown: still attributed to the parent's app.
    f.model->pin("a.desktop");
    w.view.setElsewhere(TaskbarView::Elsewhere::OnPins);
    main->here = other->here = dialog->here = nested->here = false;
    w.view.refresh();
    EXPECT(w.keys() == QStringList({"a.desktop"}) && w.group("a.desktop").mruWindow == main.get(),
           "dialog use counts elsewhere too");
    main->here = other->here = dialog->here = nested->here = true;
    w.view.refresh();

    main->close();
    EXPECT(w.buttons("a.desktop") == 1 && w.buttons("app:chooser") == 1, "parent closing first");
    EXPECT(w.group("app:chooser").isActive(), "orphaned dialog takes over the active state");
}

void testLateParentsAndCycles()
{
    Fixture f;
    Watched w(f.model.get());
    const auto a = f.open("a");
    auto b = f.open("b");
    EXPECT(w.keys() == QStringList({"a.desktop", "b.desktop"}), "no parent yet");
    b->setParentWindow(a.get());
    EXPECT(w.keys() == QStringList({"a.desktop"}), "parent set later");
    a->setParentWindow(b.get());
    EXPECT(w.keys() == QStringList({"a.desktop", "b.desktop"}), "cycle: both keep a button");
    const auto c = f.open("c", a.get());
    EXPECT(w.buttons("c.desktop") == 1, "child of a cycle keeps a button");
    a->setParentWindow(a.get());
    EXPECT(w.buttons("a.desktop") == 1, "own parent");
    a->setParentWindow(nullptr);
    b.reset();
    EXPECT(w.keys() == QStringList({"a.desktop"}), "destroyed child");

    auto unready = std::make_unique<FakeWindow>("d");
    unready->setReady(false);
    f.model->addWindow(unready.get());
    c->setParentWindow(unready.get());
    EXPECT(w.buttons("c.desktop") == 1, "parent not ready yet");
    unready->setReady(true);
    EXPECT(w.keys() == QStringList({"a.desktop", "d.desktop"}), "parent became ready");
}

void testMoves()
{
    Fixture f;
    Watched w(f.model.get());
    f.model->pin("a.desktop");
    f.model->pin("b.desktop");
    f.model->pin("c.desktop");
    const auto x = f.open("x");
    const auto hidden = f.open("hidden");
    const auto y = f.open("y");
    const auto z = f.open("z");
    hidden->here = false;
    w.view.refresh();
    w.takeLog();

    w.move(0, 1);
    EXPECT(w.takeLog().size() == 1, "a move is one signal");
    EXPECT(savedPins() == QStringList({"b.desktop", "a.desktop", "c.desktop"}), "pin move saved");
    w.move(0, 5);
    EXPECT(w.keys() == QStringList({"a.desktop", "c.desktop", "b.desktop", "app:x", "app:y", "app:z"}),
           "pin stops at the end of the pins");
    w.move(5, 0);
    EXPECT(w.keys() == QStringList({"a.desktop", "c.desktop", "b.desktop", "app:z", "app:x", "app:y"}),
           "unpinned stops after the pins");
    w.move(3, 4);
    EXPECT(w.keys().mid(3) == QStringList({"app:x", "app:z", "app:y"}), "moved past a neighbour");
    w.move(-1, 2);
    w.move(9, 2);
    w.move(4, 4);
    EXPECT(w.keys().mid(3) == QStringList({"app:x", "app:z", "app:y"}), "no-op moves");
    EXPECT(savedPins() == QStringList({"a.desktop", "c.desktop", "b.desktop"}), "pins unaffected by unpinned moves");

    TaskbarView second(f.model.get(), isHere);
    EXPECT(second.groups() == w.view.groups(), "order shared between views");
    f.model->moveApp("a.desktop", "app:x");
    EXPECT(second.groups() == w.view.groups() && w.keys().first() == "a.desktop", "model refuses to cross sections");
}

void testMovePreview()
{
    Fixture f;
    Watched w(f.model.get());
    TaskbarView other(f.model.get(), isHere);
    for (const char *id : {"a", "b", "c"})
        f.model->pin(QString(id) + ".desktop");
    const auto x = f.open("x");
    const QStringList original = w.keys();
    const QStringList pins = savedPins();
    w.takeLog();

    w.view.previewMove("a.desktop", 1);
    w.view.previewMove("a.desktop", 9);
    EXPECT(w.keys() == QStringList({"b.desktop", "c.desktop", "a.desktop", "app:x"}), "shown, within its section");
    EXPECT(savedPins() == pins && other.groups().first().key == "a.desktop", "but nowhere else");
    w.view.finishMove(false);
    EXPECT(w.keys() == original && savedPins() == pins, "undone");

    w.view.previewMove("a.desktop", 1);
    const auto y = f.open("y");
    f.model->unpin("c.desktop");
    EXPECT(w.keys() == QStringList({"b.desktop", "a.desktop", "app:x", "app:y"}), "list changes meanwhile");
    w.takeLog();
    w.view.finishMove(true);
    EXPECT(w.takeLog().isEmpty() && savedPins() == QStringList({"b.desktop", "a.desktop"}), "saved as shown");
    EXPECT(other.groups() == w.view.groups(), "for every view");

    w.view.previewMove("app:x", 3);
    x->close();
    EXPECT(w.keys() == QStringList({"b.desktop", "a.desktop", "app:y"}), "moved app closes");
    w.view.finishMove(true);
    EXPECT(w.keys() == QStringList({"b.desktop", "a.desktop", "app:y"}), "nothing left to save");
}

void testPinBefore()
{
    Fixture f;
    f.model->pin("a.desktop");
    f.model->pin("b.desktop");
    EXPECT(f.model->pinBefore("c.desktop", "b.desktop")
               && savedPins() == QStringList({"a.desktop", "c.desktop", "b.desktop"}), "in between");
    f.model->pinBefore("a.desktop", {});
    EXPECT(savedPins() == QStringList({"c.desktop", "b.desktop", "a.desktop"}), "a pinned app moves");
    f.model->pinBefore("c.desktop", "c.desktop");
    f.model->pinBefore("d.desktop", "gone.desktop");
    EXPECT(savedPins() == QStringList({"c.desktop", "b.desktop", "a.desktop", "d.desktop"}), "before itself, or nothing");
    EXPECT(!f.model->pinBefore("gone.desktop", {}) && !f.model->canPin("app:x") && !f.model->canPin({})
               && f.model->canPin("a.desktop"), "only apps can be pinned");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", home.filePath("data").toUtf8());
    qputenv("XDG_DATA_DIRS", home.filePath("none").toUtf8());
    QCoreApplication app(argc, argv);

    if (!home.isValid() || !configPath().startsWith(home.path())) {
        EXPECT(false, "isolated config dir");
        return foresttest::finish("taskbar_test");
    }

    testKeying();
    testRegroupOnAppId();
    testRegroupOnIndexChange();
    testMru();
    testPins();
    testMissingPins();
    testPathPins();
    testPinInstalledPath();
    testOrdering();
    testWorkspaces();
    testDialogs();
    testLateParentsAndCycles();
    testMoves();
    testMovePreview();
    testPinBefore();
    return foresttest::finish("taskbar_test");
}
