// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "panelhost.h"
#include "graphmonitorconfig.h"
#include "panelanchor.h"
#include "panelbutton.h"
#include "panelconfig.h"
#include "quicklaunchconfig.h"
#include <forest-theme/foresttheme.h>

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QHelpEvent>
#include <QImage>
#include <QLabel>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QToolTip>
#include <QWindow>

#include <cmath>

namespace {

void writePanel(const QList<panelconfig::PluginEntry> &applets)
{
    QSettings settings("Forest", "Panel");
    settings.setValue("panels", "panel-1");
    panelconfig::writeApplets(settings, "panel-1", applets);
}

int shownApplets(const Panel &host)
{
    const QLayout *layout = host.findChild<QFrame *>("panel")->layout();
    int count = 0;
    for (int i = 0; i < layout->count(); ++i)
        count += layout->itemAt(i)->widget() != nullptr;
    return count;
}

void addIcon(const QString &path)
{
    QDir().mkpath(QFileInfo(path).path());
    QImage image(48, 48, QImage::Format_ARGB32);
    image.fill(Qt::red);
    EXPECT(image.save(path), "icon saved");
}

QString addLauncher(const QString &dir, const QString &icon)
{
    const QString path = dir + '/' + icon + ".desktop";
    QFile file(path);
    EXPECT(file.open(QIODevice::WriteOnly), "desktop file writable");
    file.write("[Desktop Entry]\nType=Application\nName=Test\nExec=true\nIcon=" + icon.toUtf8() + '\n');
    return path;
}

bool showsIcon(const Panel &host, const QString &name)
{
    // Not findChildren<panelbutton *>(): each module has its own copy of the class.
    for (QFrame *button : host.findChildren<QFrame *>("panelButton")) {
        const QIcon icon = static_cast<panelbutton *>(button)->icon();
        if (icon.name() == name && !icon.availableSizes().isEmpty())
            return true;
    }
    return false;
}

bool waitForIcon(const Panel &host, const QString &name)
{
    QElapsedTimer timer;
    timer.start();
    while (!showsIcon(host, name) && timer.elapsed() < 5000)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    return showsIcon(host, name);
}

void testNewIcons(const QTemporaryDir &home)
{
    const QString icons = home.filePath("data/icons");
    {
        QSettings settings("Forest", panelconfig::instanceSettings("quicklaunch-1"));
        quicklaunchconfig::writeLaunchers(settings, {addLauncher(home.path(), "zztoplevel"),
            addLauncher(home.path(), "zzthemed"), addLauncher(home.path(), "zznewdir")});
    }
    writePanel({{"quicklaunch", "quicklaunch-1"}});

    // A loaded icon cache hides new icons from libqtxdg.
    const QString updater = QStandardPaths::findExecutable("gtk-update-icon-cache");
    if (!updater.isEmpty()) {
        QThread::msleep(20);
        EXPECT(QProcess::execute(updater, {"-f", "-t", "-q", icons + "/hicolor"}) == 0, "icon cache written");
        QThread::msleep(20);
    }

    PanelHost shell;
    shell.setupPlug();
    const Panel &host = *shell.panels().first();
    EXPECT(!showsIcon(host, "zzthemed"), "icon missing at first");
    addIcon(icons + "/hicolor/48x48/apps/zzthemed.png");
    EXPECT(waitForIcon(host, "zzthemed"), "icon added to hicolor shows up");
    addIcon(icons + "/hicolor/64x64/apps/zznewdir.png");
    EXPECT(waitForIcon(host, "zznewdir"), "icon added in a new directory shows up");
    addIcon(icons + "/zztoplevel.png");
    EXPECT(waitForIcon(host, ""), "icon added outside a theme shows up"); // these have no name
}

QList<QWidget *> widgets(const Panel *panel)
{
    const QLayout *layout = panel->findChild<QFrame *>("panel")->layout();
    QList<QWidget *> list;
    for (int i = 0; i < layout->count(); ++i) {
        if (QWidget *widget = layout->itemAt(i)->widget())
            list.append(widget);
    }
    return list;
}

void testReload()
{
    using Edges = QList<Qt::Edge>;
    PanelHost host;
    const auto edges = [&] {
        Edges list;
        for (const Panel *panel : host.panels())
            list.append(panel->edge());
        return list;
    };
    writePanel({{"clock", "clock-1"}, {"separator", "separator-1"}, {"systray", "systray-1"}});
    host.setupPlug();
    const QPointer<Panel> first = host.panels().value(0);
    const QList<QWidget *> before = widgets(first);
    EXPECT(before.size() == 3 && edges() == Edges{Qt::BottomEdge}, "one panel");

    // Reordered, with one added: the rest are the same widgets.
    writePanel({{"systray", "systray-1"}, {"clock", "clock-2"}, {"clock", "clock-1"}, {"separator", "separator-1"}});
    host.reload();
    QList<QWidget *> after = widgets(first);
    EXPECT(host.panels() == QList<Panel *>{first} && after.size() == 4 && after[0] == before[2]
           && after[2] == before[0] && after[3] == before[1], "unchanged applets kept and reordered");

    // A second panel, taking an applet along.
    QSettings settings("Forest", "Panel");
    const QString second = panelconfig::addPanel(settings);
    settings.sync();
    host.reload();
    EXPECT(second == "panel-2" && edges() == Edges({Qt::BottomEdge, Qt::TopEdge}), "added on the free edge");
    EXPECT(widgets(host.panels().value(1)).isEmpty() && host.panels().value(1)->window()->height() > 0, "empty panel has a size");
    const QPointer<QWidget> clock = after[2];
    const QPointer<QWidget> tray = after[0];
    panelconfig::writeApplets(settings, "panel-1", {{"clock", "clock-1"}});
    panelconfig::writeApplets(settings, "panel-2", {{"systray", "systray-1"}, {"systray", "systray-2"}});
    settings.sync();
    host.reload();
    EXPECT(widgets(first) == QList<QWidget *>{clock} && !tray && widgets(host.panels().value(1)).size() == 1, "applet moved");
    panelconfig::writeApplets(settings, "panel-1", {{"clock", "clock-1"}, {"systray", "systray-2"}});
    settings.sync();
    host.reload();
    EXPECT(widgets(first).size() == 2 && widgets(host.panels().value(1)).isEmpty(), "single applets limited across panels");

    // Swapping, with a hidden panel, keeps both windows.
    settings.setValue("panel-2/autohide", true);
    panelconfig::moveToEdge(settings, "panel-1", Qt::TopEdge);
    settings.sync();
    const QPointer<Panel> other = host.panels().value(1);
    host.reload();
    EXPECT(edges() == Edges({Qt::TopEdge, Qt::BottomEdge}) && host.panels() == QList<Panel *>({first, other}), "swapped");

    // Hand-edited: two on one edge, and more panels than edges.
    settings.setValue("panel-2/position", "Top");
    QStringList ids{"panel-1", "panel-2"};
    for (const char *id : {"panel-3", "panel-4", "panel-5"}) {
        settings.setValue(QString(id) + "/position", "Top");
        ids.append(id);
    }
    settings.setValue("panels", ids);
    settings.sync();
    host.reload();
    EXPECT(edges() == Edges({Qt::TopEdge, Qt::BottomEdge, Qt::LeftEdge, Qt::RightEdge}),
           "later panels moved to a free edge, or skipped");

    settings.setValue("panels", "panel-2");
    settings.sync();
    host.reload();
    EXPECT(!first && host.panels() == QList<Panel *>{other}, "panel removed");
    settings.clear();
}

void testCornerPriorityRemap()
{
    struct MapLog : QObject {
        QHash<QWidget *, QString> shells;
        QStringList events;
        bool eventFilter(QObject *obj, QEvent *event) override {
            if (event->type() != QEvent::Show && event->type() != QEvent::Hide)
                return false;
            const auto it = shells.constFind(qobject_cast<QWidget *>(obj));
            if (it != shells.cend())
                events.append((event->type() == QEvent::Show ? QStringLiteral("show:") : QStringLiteral("hide:")) + *it);
            return false;
        }
    } log;
    qApp->installEventFilter(&log);

    QSettings settings("Forest", "Panel");
    settings.clear();
    settings.setValue("panels", QStringList{"panel-1", "panel-2"});
    settings.setValue("panel-1/position", "Top");
    settings.setValue("panel-2/position", "Left");
    panelconfig::writeApplets(settings, "panel-1", {{"clock", "clock-1"}});
    panelconfig::writeApplets(settings, "panel-2", {{"quicklaunch", "quicklaunch-1"}});
    settings.sync();

    PanelHost host;
    host.setupPlug();
    EXPECT(host.panels().size() == 2, "two panels created");
    if (host.panels().size() != 2) {
        qApp->removeEventFilter(&log);
        return;
    }
    const QPointer<Panel> p1 = host.panels().at(0);
    const QPointer<Panel> p2 = host.panels().at(1);
    const QPointer<QWidget> clockW = widgets(p1).value(0);
    const QPointer<QWidget> qlW = widgets(p2).value(0);
    log.shells.insert(p1->window(), "panel-1");
    log.shells.insert(p2->window(), "panel-2");

    // Unchanged panel order does not remap kept panels.
    settings.setValue("panel-1/length", "contents");
    settings.sync();
    log.events.clear();
    host.reload();
    EXPECT(log.events.isEmpty(), "unchanged order does not remap panels");

    // Adding a panel at the end keeps earlier panels mapped.
    settings.setValue("panels", QStringList{"panel-1", "panel-2", "panel-3"});
    settings.setValue("panel-3/position", "Bottom");
    settings.sync();
    log.events.clear();
    host.reload();
    EXPECT(log.events.isEmpty() && host.panels().size() == 3, "appending panel keeps earlier panels mapped");
    const QPointer<Panel> p3 = host.panels().at(2);
    log.shells.insert(p3->window(), "panel-3");

    // Moving panel-3 to the front keeps panel-3 mapped and remaps panel-1, panel-2 in order.
    settings.setValue("panels", QStringList{"panel-3", "panel-1", "panel-2"});
    settings.sync();
    log.events.clear();
    host.reload();
    EXPECT(host.panels() == QList<Panel *>({p3, p1, p2}), "panels list matches new order");
    EXPECT(log.events == QStringList({"hide:panel-1", "hide:panel-2", "show:panel-1", "show:panel-2"}),
           "out-of-order panels unmapped before remapping in panels order");
    EXPECT(p1 && p2 && p3 && clockW && qlW, "kept panels and applets survive remap");

    // Inserting a new panel ahead of kept panels unmaps kept panels before showing them after it.
    settings.setValue("panels", QStringList{"panel-4", "panel-3", "panel-1", "panel-2"});
    settings.setValue("panel-4/position", "Right");
    settings.sync();
    log.events.clear();
    host.reload();
    EXPECT(host.panels().size() == 4 && host.panels().at(0)->id() == "panel-4", "new panel inserted first");
    EXPECT(log.events == QStringList({"hide:panel-3", "hide:panel-1", "hide:panel-2",
                                      "show:panel-3", "show:panel-1", "show:panel-2"}),
           "kept panels remapped after new leading panel");

    // Removing the leading panel leaves remaining panels mapped without churn.
    settings.setValue("panels", QStringList{"panel-3", "panel-1", "panel-2"});
    settings.sync();
    log.events.clear();
    host.reload();
    EXPECT(log.events.isEmpty() && host.panels() == QList<Panel *>({p3, p1, p2}),
           "removing panel keeps remaining panels mapped");

    qApp->removeEventFilter(&log);
    settings.clear();
}

void testLayout(const QTemporaryDir &home)
{
    QSettings settings("Forest", "Panel");
    PanelHost host;
    const auto apply = [&](const QList<panelconfig::PluginEntry> &applets, const char *length, const char *alignment) {
        writePanel(applets);
        settings.setValue("panel-1/length", length);
        settings.setValue("panel-1/alignment", alignment);
        settings.sync();
        host.reload();
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    };
    const auto frame = [&] { return host.panels().first()->findChild<QFrame *>("panel"); };
    const auto item = [&](int i) { return widgets(host.panels().first()).at(i)->geometry(); };
    const auto near = [](int a, int b) { return qAbs(a - b) <= 1; };
    const auto mask = [&] { return host.panels().first()->window()->windowHandle()->mask().boundingRect(); };

    const QList<panelconfig::PluginEntry> clock{{"clock", "clock-1"}};
    qApp->setStyleSheet("#panel { min-height: 30; max-height: 30; } #panelButton { min-width: 20px; }"); // thickness comes from the theme
    writePanel(clock);
    host.setupPlug();
    host.panels().first()->window()->move(100, 100); // away from the pointer, which rests at 0,0
    host.panels().first()->window()->resize(800, host.panels().first()->window()->height());
    apply(clock, "full", "start");
    const int width = item(0).width();
    EXPECT(frame()->width() == 800 && item(0).left() == 0 && width < 400 && mask().isEmpty(), "full, start");
    apply(clock, "full", "center");
    EXPECT(near(item(0).center().x(), 400) && item(0).width() == width, "full, center");
    apply(clock, "full", "end");
    EXPECT(item(0).right() == 799 && item(0).width() == width, "full, end");

    const QList<panelconfig::PluginEntry> stretched{
        {"stretcher", "stretcher-1"}, {"clock", "clock-1"}, {"stretcher", "stretcher-2"}};
    apply(stretched, "full", "end");
    EXPECT(near(item(0).width(), item(2).width()) && item(2).right() == 799 && item(1).width() == width, "stretchers share");

    apply(stretched, "contents", "start");
    EXPECT(frame()->geometry().left() == 0 && frame()->width() == width && item(0).width() == 0, "fits, start");
    EXPECT(mask() == QRect(0, 0, width, 30), "rest is click-through");
    apply(stretched, "contents", "end");
    EXPECT(frame()->geometry().right() == 799 && mask().left() == 800 - width && mask().right() == 799, "fits, end");
    apply(stretched, "contents", "center");
    EXPECT(near(frame()->geometry().center().x(), 400) && near(mask().center().x(), 400) && mask().width() == width, "fits, center");
    const QList<panelconfig::PluginEntry> clocks{{"clock", "clock-1"}, {"clock", "clock-2"}};
    apply(clocks, "contents", "center");
    EXPECT(frame()->width() == 2 * width && mask().width() == 2 * width, "grows with its contents");

    // Hidden, the hover strip takes the whole edge.
    settings.setValue("panel-1/autohide", true);
    settings.setValue("panel-1/autohide_delay", 0);
    apply(clocks, "contents", "end");
    QElapsedTimer timer;
    timer.start();
    while (frame()->isVisible() && timer.elapsed() < 3000)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    EXPECT(!frame()->isVisible() && mask() == QRect(0, 29, 800, 1), "hover strip");
    host.panels().first()->window()->resize(600, host.panels().first()->window()->height());
    QCoreApplication::processEvents();
    EXPECT(mask() == QRect(0, 29, 600, 1), "strip follows a screen change");
    settings.setValue("panel-1/autohide", false);

    // Only the taskbar gives way when there isn't enough room.
    {
        QSettings taskbar("Forest", "Taskbar");
        taskbar.beginWriteArray("pins");
        for (int i = 0; i < 60; ++i) {
            taskbar.setArrayIndex(i);
            taskbar.setValue("app", addLauncher(home.path(), QString("zzpin%1").arg(i)));
        }
        taskbar.endArray();
    }
    for (const char *length : {"full", "contents"}) {
        apply({{"clock", "clock-1"}, {"taskbar", "taskbar-1"}, {"clock", "clock-2"}}, length, "start");
        EXPECT(host.panels().first()->window()->width() == 600 && frame()->width() == 600, "not wider than the screen");
        EXPECT(item(0).width() == width && item(2).width() == width && item(1).width() == 600 - 2 * width && item(2).right() == 599,
               "taskbar shrunk");
    }
    settings.clear();
    qApp->setStyleSheet({});
}

void testVertical()
{
    QSettings settings("Forest", "Panel");
    PanelHost host;
    const auto process = [] {
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    };
    const auto apply = [&](const QList<panelconfig::PluginEntry> &applets, const char *position, const char *length, const char *alignment) {
        writePanel(applets);
        settings.setValue("panel-1/position", position);
        settings.setValue("panel-1/length", length);
        settings.setValue("panel-1/alignment", alignment);
        settings.sync();
        host.reload();
        QWidget *shell = host.panels().first()->window();
        if (panelOrientation(host.panels().first()->edge()) == Qt::Vertical) // as the compositor would
            shell->resize(shell->width(), 600);
        else
            shell->resize(800, shell->height());
        process();
    };
    const auto shell = [&] { return host.panels().first()->window(); };
    const auto frame = [&] { return host.panels().first()->findChild<QFrame *>("panel"); };
    const auto item = [&](int i) { return widgets(host.panels().first()).at(i)->geometry(); };
    const auto text = [&](int i) { return static_cast<panelbutton *>(widgets(host.panels().first()).at(i))->text(); };
    const auto mask = [&] { return shell()->windowHandle()->mask().boundingRect(); };
    const auto near = [](int a, int b) { return qAbs(a - b) <= 1; };

    qApp->setStyleSheet("#panel { min-height: 30; max-height: 30; }"
                        "#panel[orientation=\"vertical\"] { min-height: 0; max-height: 16777215; min-width: 56; max-width: 56; }");
    const QList<panelconfig::PluginEntry> clock{{"clock", "clock-1"}};
    writePanel(clock);
    host.setupPlug();
    shell()->move(100, 100);
    apply(clock, "Bottom", "full", "start");
    const QPointer<QWidget> widget = widgets(host.panels().first()).first();
    EXPECT(shell()->height() == 30 && !text(0).contains('\n'), "horizontal at first");

    apply(clock, "Left", "full", "start");
    EXPECT(widget && widget == widgets(host.panels().first()).first(), "same applet after moving");
    EXPECT(shell()->width() == 56 && frame()->size() == QSize(56, 600), "vertical size from the theme");
    EXPECT(text(0).count('\n') == 2 && text(0).endsWith(QDate::currentDate().toString("dd/MM")), "stacked clock");
    const int height = item(0).height();
    EXPECT(item(0).top() == 0 && item(0).width() == 56 && height > 20 && height < 200, "top");
    apply(clock, "Left", "full", "center");
    EXPECT(near(item(0).center().y(), 300) && item(0).height() == height, "center");
    apply(clock, "Right", "full", "end");
    EXPECT(item(0).bottom() == 599 && item(0).height() == height, "bottom");

    apply(clock, "Right", "contents", "end");
    EXPECT(frame()->geometry() == QRect(0, 600 - height, 56, height) && mask() == frame()->geometry(), "fits, bottom");
    apply(clock, "Right", "contents", "center");
    EXPECT(near(mask().center().y(), 300) && mask().size() == QSize(56, height), "fits, center");
    apply(clock, "Left", "contents", "start");
    EXPECT(mask() == QRect(0, 0, 56, height), "fits, top");

    const QList<panelconfig::PluginEntry> stretched{
        {"clock", "clock-1"}, {"separator", "separator-1"}, {"stretcher", "stretcher-1"}, {"clock", "clock-2"}};
    apply(stretched, "Left", "full", "center");
    EXPECT(item(0).top() == 0 && item(3).bottom() == 599 && item(2).height() > 200, "stretcher takes the height");

    // Only the taskbar gives way; its pins are left over from testLayout().
    apply({{"clock", "clock-1"}, {"taskbar", "taskbar-1"}, {"clock", "clock-2"}}, "Left", "full", "start");
    EXPECT(shell()->height() == 600 && item(0).height() == height && item(2).height() == height
           && item(1).height() == 600 - 2 * height, "taskbar shrunk");

    settings.setValue("panel-1/autohide", true);
    settings.setValue("panel-1/autohide_delay", 0);
    apply(clock, "Right", "contents", "start");
    QElapsedTimer timer;
    timer.start();
    while (frame()->isVisible() && timer.elapsed() < 3000)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    EXPECT(mask() == QRect(55, 0, 1, 600), "hover strip");
    // Turned while hidden.
    apply(clock, "Bottom", "full", "start");
    settings.setValue("panel-1/autohide", false);
    apply(clock, "Bottom", "full", "start");
    EXPECT(shell()->height() == 30 && frame()->size() == QSize(800, 30) && item(0).height() == 30
           && !text(0).contains('\n'), "horizontal again");
    settings.clear();
    qApp->setStyleSheet({});
}

// With the real themes, whose rules for one orientation mustn't affect the other.
void testThemes()
{
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    QSettings settings("Forest", "Panel");
    const auto process = [] {
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    };
    const struct { const char *name; int baseline; } themes[] = {
        {"Round-Dark", 36},
        {"Circle-Light", 48},
    };
    for (const auto &theme : themes) {
        qApp->setStyleSheet(foresttheme::stylesheet(dir, foresttheme::chain(dir, theme.name), {"forest", "shared"}));
        PanelHost host;
        writePanel({{"quicklaunch", "quicklaunch-1"}, {"separator", "separator-1"}});
        host.setupPlug();
        QWidget *shell = host.panels().first()->window();
        const auto sizes = [&](const char *position) {
            settings.setValue("panel-1/position", position);
            settings.sync();
            host.reload();
            if (panelOrientation(host.panels().first()->edge()) == Qt::Vertical)
                shell->resize(shell->width(), 600);
            else
                shell->resize(800, shell->height());
            process();
            QList<QSize> list{host.panels().first()->findChild<QFrame *>("panel")->size()};
            for (const QWidget *widget : widgets(host.panels().first()))
                list.append(widget->size());
            // Not in the panel's own list: what the theme does to a workspace button.
            QFrame button(host.panels().first()->findChild<QFrame *>("panel"));
            button.setObjectName("panelDeskButton");
            button.setProperty("active", true);
            button.ensurePolished();
            list.append(button.minimumSize());
            list.append(button.maximumSize());
            return list;
        };

        // Icon-only vertical panel matches horizontal baseline thickness.
        const QList<QSize> iconBottom = sizes("Bottom");
        const QList<QSize> iconLeft = sizes("Left");
        EXPECT(iconBottom.at(0) == QSize(800, theme.baseline) && iconLeft.at(0) == QSize(theme.baseline, 600),
               theme.name);

        // Adding a clock widens a vertical panel when it needs more room; removing it shrinks back.
        writePanel({{"clock", "clock-1"}, {"separator", "separator-1"}, {"quicklaunch", "quicklaunch-1"}});
        const QList<QSize> bottom = sizes("Bottom");
        const QList<QSize> left = sizes("Left");
        const int clockWidth = widgets(host.panels().first()).at(0)->sizeHint().width();
        EXPECT(left.at(0).width() >= theme.baseline && left.at(0).width() >= clockWidth
               && left.at(1).width() >= clockWidth && left.at(2).height() < 12
               && left.at(3).width() == left.at(1).width(), theme.name);
        EXPECT(bottom.at(5).width() < 30 && left.at(5).width() > 100 && left.at(5).height() < 40, "workspace button");
        EXPECT(sizes("Top") == bottom, "nothing left over from the vertical one");

        // Removing the clock shrinks the vertical panel back to baseline.
        writePanel({{"quicklaunch", "quicklaunch-1"}});
        const QList<QSize> shrunk = sizes("Left");
        EXPECT(shrunk.at(0) == QSize(theme.baseline, 600), "vertical shrinks back to baseline");
        settings.clear();
    }
    qApp->setStyleSheet({});
}

void testThicknessFromContents()
{
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    QSettings settings("Forest", "Panel");
    const auto process = [] {
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    };

    const QString roundCss = foresttheme::stylesheet(dir, foresttheme::chain(dir, "Round-Dark"), {"forest", "shared"});
    const QString circleCss = foresttheme::stylesheet(dir, foresttheme::chain(dir, "Circle-Light"), {"forest", "shared"});
    qApp->setStyleSheet(roundCss);

    writePanel({{"quicklaunch", "quicklaunch-1"}, {"clock", "clock-1"}});
    settings.setValue("panel-1/position", "Left");
    settings.sync();
    PanelHost host;
    host.setupPlug();
    QWidget *shell = host.panels().first()->window();
    shell->resize(shell->width(), 600);
    process();

    // Clock widens Round-Dark vertical panel beyond 36px and keeps steady thickness across ticks.
    const int withClock = shell->width();
    auto *clock = static_cast<panelbutton *>(widgets(host.panels().first()).at(1));
    EXPECT(withClock > 36 && withClock >= clock->sizeHint().width() + 6, "clock widens vertical panel");
    const QSize hintBefore = clock->sizeHint();
    clock->setText(QStringLiteral("1:11\n01/01"));
    process();
    EXPECT(clock->sizeHint() == hintBefore && shell->width() == withClock, "narrow time tick keeps thickness");
    clock->setText(QStringLiteral("23:59\n28/12"));
    process();
    EXPECT(clock->sizeHint() == hintBefore && shell->width() == withClock, "wide time tick keeps thickness");

    // Removing the clock shrinks back to 36px; live theme switch grows to 48px and shrinks back to 36px.
    writePanel({{"quicklaunch", "quicklaunch-1"}});
    host.reload();
    process();
    EXPECT(shell->width() == 36, "vertical panel returns to 36px baseline without clock");

    // Graphs, workspace switcher, and taskbar icons fit inside the baseline in both themes.
    writePanel({{"cpumonitor", "cpumonitor-1"}, {"deskswitch", "deskswitch-1"}, {"taskbar", "taskbar-1"}});
    host.reload();
    process();
    EXPECT(shell->width() == 36, "graphs, deskswitch and taskbar stay at Round-Dark 36px baseline");

    qApp->setStyleSheet(circleCss);
    process();
    EXPECT(shell->width() == 48, "live switch to Circle-Light grows vertical panel to 48px");

    qApp->setStyleSheet(roundCss);
    process();
    EXPECT(shell->width() == 36, "live switch back to Round-Dark shrinks vertical panel to 36px");

    // Sensors text mode widens Round-Dark vertical panel and stays steady across reading changes.
    writePanel({{"sensors", "sensors-1"}});
    host.reload();
    process();
    const int withSensors = shell->width();
    QWidget *sensorWidget = widgets(host.panels().first()).value(0);
    QLabel *tempLabel = sensorWidget ? sensorWidget->findChild<QLabel *>() : nullptr;
    EXPECT(tempLabel && withSensors > 36 && withSensors >= tempLabel->sizeHint().width() + 6,
           "sensors text widens vertical panel");
    if (tempLabel) {
        const QSize sensorHint = tempLabel->sizeHint();
        tempLabel->setText(QStringLiteral("41\u00B0C"));
        process();
        EXPECT(tempLabel->sizeHint() == sensorHint && shell->width() == withSensors, "narrow temp keeps thickness");
        tempLabel->setText(QStringLiteral("88\u00B0C"));
        process();
        EXPECT(tempLabel->sizeHint() == sensorHint && shell->width() == withSensors, "wide temp keeps thickness");
    }

    // fit_contents vertical panel updates its input mask width when contents widen it.
    writePanel({{"clock", "clock-1"}});
    settings.setValue("panel-1/length", "contents");
    settings.sync();
    host.reload();
    process();
    EXPECT(shell->width() == withClock && shell->windowHandle()->mask().boundingRect().width() == withClock,
           "fit_contents mask follows widened vertical panel");
    settings.setValue("panel-1/length", "full");

    // Horizontal panel grows when font makes contents taller than baseline, and shrinks back.
    writePanel({{"clock", "clock-1"}});
    settings.setValue("panel-1/position", "Bottom");
    settings.sync();
    host.reload();
    shell->resize(800, shell->height());
    process();
    EXPECT(shell->height() == 36, "horizontal panel starts at 36px baseline");

    qApp->setStyleSheet(roundCss + QStringLiteral("\n#panelButton { font-size: 32pt; }\n"));
    process();
    EXPECT(shell->height() > 36, "large font grows horizontal panel beyond baseline");

    qApp->setStyleSheet(roundCss);
    process();
    EXPECT(shell->height() == 36, "restoring theme shrinks horizontal panel back to baseline");

    settings.clear();
    qApp->setStyleSheet({});
}

// Every visible theme parses cleanly in Qt at multiple scales and cascades font sizes properly.
void testThemeScaling()
{
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    static QStringList qssWarnings;
    qssWarnings.clear();
    const QtMessageHandler prev = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &, const QString &msg) {
        if (type == QtWarningMsg && msg.contains(QStringLiteral("stylesheet"), Qt::CaseInsensitive))
            qssWarnings.append(msg);
    });

    const QList<foresttheme::Info> themes = foresttheme::list(dir);
    EXPECT(themes.size() >= 4, "visible themes found for QSS check");
    for (const foresttheme::Info &info : themes) {
        const QStringList chain = foresttheme::chain(dir, info.id);
        for (const double s : {0.75, 1.0, 1.5, 2.5}) {
            for (const QString &comp : {QStringLiteral("forest"), QStringLiteral("settings"),
                                        QStringLiteral("login"), QStringLiteral("logout"), QStringLiteral("biome")}) {
                qApp->setStyleSheet(foresttheme::stylesheet(dir, chain, {comp, QStringLiteral("shared")}, s));
                QWidget probe;
                probe.ensurePolished();
            }
        }
    }
    EXPECT(qssWarnings.isEmpty(), "Qt parsed every scaled theme stylesheet without warnings");

    // Verify * { font-size } scales unstyled labels while explicit theme font-size rules still win.
    const double basePt = QApplication::font().pointSizeF() > 0.0
        ? QApplication::font().pointSizeF() : foresttheme::defaultSystemFontSize();
    const QStringList roundChain = foresttheme::chain(dir, QStringLiteral("Round-Dark"));
    qApp->setStyleSheet(foresttheme::stylesheet(dir, roundChain, {QStringLiteral("forest"), QStringLiteral("shared")}, 1.5));
    {
        QLabel plain(QStringLiteral("Hello"));
        QLabel badge(QStringLiteral("3"));
        badge.setObjectName(QStringLiteral("taskbarBadge")); // forest.css sets font-size: 7pt
        plain.ensurePolished();
        badge.ensurePolished();
        EXPECT(std::abs(plain.font().pointSizeF() - basePt * 1.5) < 0.1,
               "universal rule scales plain label font to 150%");
        EXPECT(std::abs(badge.font().pointSizeF() - 10.5) < 0.1,
               "specific #taskbarBadge font-size beats * and scales 7pt -> 10.5pt");
    }

    // UI scale 150% with text scale 100% keeps label fonts unscaled while growing #panel.
    qApp->setStyleSheet(foresttheme::stylesheet(dir, roundChain, {QStringLiteral("forest"), QStringLiteral("shared")}, 1.5, 1.0));
    {
        QLabel plain(QStringLiteral("Hello"));
        QLabel badge(QStringLiteral("3"));
        badge.setObjectName(QStringLiteral("taskbarBadge"));
        QFrame panel;
        panel.setObjectName(QStringLiteral("panel"));
        plain.ensurePolished();
        badge.ensurePolished();
        panel.ensurePolished();
        EXPECT(std::abs(plain.font().pointSizeF() - basePt) < 0.1, "textScale=1.0 keeps plain label font at 100%");
        EXPECT(std::abs(badge.font().pointSizeF() - 7.0) < 0.1, "textScale=1.0 keeps #taskbarBadge at 7pt");
        EXPECT(panel.minimumHeight() >= 45, "scale=1.5 grows #panel min-height from 30 to 45+");
    }

    qApp->setStyleSheet({});
    qInstallMessageHandler(prev);
}

void testPerPanelSize()
{
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    const auto process = [] {
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    };

    // Pure config resolution and clamping.
    {
        const panelconfig::PanelScale g100{100, 100, true};
        const panelconfig::PanelScale g125_150{125, 150, true};
        auto s = panelconfig::resolveScale(std::nullopt, std::nullopt, g100);
        EXPECT(s.uiPercent == 100 && s.textPercent == 100 && s.matchesGlobal, "default matches global");
        s = panelconfig::resolveScale(150, std::nullopt, g100);
        EXPECT(s.uiPercent == 150 && s.textPercent == 150 && !s.matchesGlobal, "own size drives auto text size");
        s = panelconfig::resolveScale(std::nullopt, 130, g100);
        EXPECT(s.uiPercent == 100 && s.textPercent == 130 && !s.matchesGlobal, "own text size alone");
        s = panelconfig::resolveScale(125, std::nullopt, g125_150);
        EXPECT(s.uiPercent == 125 && s.textPercent == 125 && !s.matchesGlobal, "own size overrides global text size");
        s = panelconfig::resolveScale(125, 150, g125_150);
        EXPECT(s.uiPercent == 125 && s.textPercent == 150 && s.matchesGlobal, "explicit values matching global skip sheet");
        EXPECT(panelconfig::scalePx(0, 1.5) == 0 && panelconfig::scalePx(35, 1.5) == 53
               && panelconfig::scalePx(40, 1.5) == 60 && panelconfig::scalePx(1, 0.75) == 1, "scalePx rounding");
    }

    QSettings forestSettings("Forest", "Forest");
    forestSettings.setValue("theme", "Round-Dark");
    forestSettings.remove("ui_size");
    forestSettings.remove("ui_text_size");
    forestSettings.sync();

    const QString roundCss = foresttheme::stylesheet(dir, foresttheme::chain(dir, "Round-Dark"), {"forest", "shared"});
    const QString circleCss = foresttheme::stylesheet(dir, foresttheme::chain(dir, "Circle-Light"), {"forest", "shared"});
    const QFont origFont = QApplication::font();
    const double basePt = origFont.pointSizeF() > 0.0 ? origFont.pointSizeF() : foresttheme::defaultSystemFontSize();
    qApp->setStyleSheet(roundCss);

    QSettings panelSettings("Forest", "Panel");
    panelSettings.clear();
    panelSettings.setValue("panels", QStringList{"panel-1", "panel-2"});
    panelSettings.setValue("panel-1/position", "Bottom");
    panelSettings.setValue("panel-2/position", "Top");
    {
        QSettings sensorSettings("Forest", panelconfig::instanceSettings("sensors-1"));
        sensorSettings.setValue("display", "bars");
        sensorSettings.setValue("barwidth", 6);
        sensorSettings.setValue("barspacing", 2);
        sensorSettings.setValue("margin", 4);
        sensorSettings.sync();
    }
    panelconfig::writeApplets(panelSettings, "panel-1",
                              {{"quicklaunch", "quicklaunch-1"}, {"clock", "clock-1"},
                               {"cpumonitor", "cpumonitor-1"}, {"taskbar", "taskbar-1"},
                               {"sensors", "sensors-1"}});
    panelconfig::writeApplets(panelSettings, "panel-2",
                              {{"quicklaunch", "quicklaunch-2"}, {"clock", "clock-2"}});
    panelSettings.sync();

    PanelHost host;
    host.set_themes_dir(dir);
    host.setupPlug();
    for (Panel *p : host.panels())
        p->window()->resize(800, p->window()->height());
    process();

    Panel *p1 = host.panels().value(0);
    Panel *p2 = host.panels().value(1);
    EXPECT(p1 && p2, "two panels loaded");
    if (!p1 || !p2)
        return;

    const auto frame = [](Panel *p) { return p->findChild<QFrame *>("panel"); };
    const auto firstIconSize = [](Panel *p) {
        for (QFrame *b : p->findChildren<QFrame *>("panelButton")) {
            if (b->property("buttontype").toString() == "Icon")
                return static_cast<panelbutton *>(b)->iconSize();
        }
        return QSize();
    };
    const auto clockFontPt = [](Panel *p) {
        for (QFrame *b : p->findChildren<QFrame *>("panelButton")) {
            if (b->property("buttontype").toString() == "Text")
                return b->font().pointSizeF();
        }
        return 0.0;
    };
    const auto graphWidth = [](Panel *p) {
        const QList<QWidget *> w = widgets(p);
        if (w.size() >= 3 && w.at(2)->layout() && w.at(2)->layout()->count() > 0) {
            if (QWidget *g = w.at(2)->layout()->itemAt(0)->widget())
                return g->minimumWidth();
        }
        return 0;
    };
    const auto sensorBarsLayout = [](Panel *p) -> QLayout * {
        if (QFrame *bars = p->findChild<QFrame *>("sensorBars"))
            return bars->layout();
        return nullptr;
    };
    const auto taskbarMinW = [](Panel *p) {
        const QList<QWidget *> w = widgets(p);
        return w.size() >= 4 ? w.at(3)->minimumSizeHint().width() : 0;
    };

    EXPECT(frame(p1)->styleSheet().isEmpty() && frame(p2)->styleSheet().isEmpty(), "global panels skip per-panel stylesheet");
    EXPECT(p1->window()->height() == 36 && p2->window()->height() == 36, "baseline 36px on both panels");
    EXPECT(firstIconSize(p1) == QSize(22, 22) && firstIconSize(p2) == QSize(22, 22), "baseline 22px icons");
    EXPECT(graphWidth(p1) == graphmonitorconfig::width_default, "baseline graph width");
    EXPECT(taskbarMinW(p1) == 40, "baseline taskbar minimumLength");
    EXPECT(sensorBarsLayout(p1) && sensorBarsLayout(p1)->spacing() == 2
           && sensorBarsLayout(p1)->contentsMargins().left() == 4, "baseline sensor bar layout");

    // Scale panel 1 to 150%; panel 2 and unparented menus/popups stay at 100%.
    panelSettings.setValue("panel-1/size", 150);
    panelSettings.sync();
    host.reload();
    process();

    EXPECT(!frame(p1)->styleSheet().isEmpty() && frame(p2)->styleSheet().isEmpty(), "only customized panel gets stylesheet");
    EXPECT(p1->window()->height() >= 52 && p1->window()->height() <= 56, "panel 1 scales to ~53-54px at 150%");
    EXPECT(p2->window()->height() == 36, "panel 2 unaffected by panel 1 size");
    EXPECT(firstIconSize(p1) == QSize(33, 33) && firstIconSize(p2) == QSize(22, 22), "icons scale on panel 1 only");
    EXPECT(std::abs(clockFontPt(p1) - basePt * 1.5) < 0.2, "panel 1 clock text scales to 150%");
    EXPECT(std::abs(clockFontPt(p2) - basePt) < 0.2, "panel 2 clock text stays 100%");
    EXPECT(graphWidth(p1) == panelconfig::scalePx(graphmonitorconfig::width_default, 1.5), "graph width scales to 150%");
    EXPECT(taskbarMinW(p1) == 60, "taskbar minimumLength scales to 60px");
    EXPECT(sensorBarsLayout(p1) && sensorBarsLayout(p1)->spacing() == 3
           && sensorBarsLayout(p1)->contentsMargins().left() == 6, "sensor bar spacing/margin scale to 150%");

    QLabel unparentedPopup;
    unparentedPopup.ensurePolished();
    EXPECT(std::abs(unparentedPopup.font().pointSizeF() - basePt) < 0.2, "unparented popup stays at global font size");

    // Independent text size: 150% panel with 100% text.
    panelSettings.setValue("panel-1/text_size", 100);
    panelSettings.sync();
    host.reload();
    process();
    EXPECT(firstIconSize(p1) == QSize(33, 33) && std::abs(clockFontPt(p1) - basePt) < 0.2,
           "independent text_size=100 keeps 150% icons with 100% text");

    // Global size with custom text_size=200: C++ sizes stay 100%, text scales to 200%.
    panelSettings.remove("panel-1/size");
    panelSettings.setValue("panel-1/text_size", 200);
    panelSettings.sync();
    host.reload();
    process();
    EXPECT(!frame(p1)->styleSheet().isEmpty() && firstIconSize(p1) == QSize(22, 22)
           && graphWidth(p1) == graphmonitorconfig::width_default && taskbarMinW(p1) == 40
           && std::abs(clockFontPt(p1) - basePt * 2.0) < 0.2,
           "text_size alone scales text while keeping 100% icons and C++ sizes");

    // Theme reload via _forest_style_revision rebuilds panel 1's stylesheet at its 150% scale.
    panelSettings.setValue("panel-1/size", 150);
    panelSettings.remove("panel-1/text_size");
    panelSettings.sync();
    host.reload();
    process();

    forestSettings.setValue("theme", "Circle-Light");
    forestSettings.sync();
    qApp->setStyleSheet(circleCss);
    qApp->setProperty("_forest_style_revision", qApp->property("_forest_style_revision").toInt() + 1);
    process();
    EXPECT(p1->window()->height() >= 70 && p1->window()->height() <= 74, "loadstylesheet rebuilds panel 1 with Circle-Light at 150%");
    EXPECT(p2->window()->height() == 48, "panel 2 follows Circle-Light at 100%");

    // ApplicationFontChange updates scaled panel's base font size.
    QFont bigger = origFont;
    bigger.setPointSizeF(basePt + 4.0);
    QApplication::setFont(bigger);
    process();
    EXPECT(std::abs(clockFontPt(p1) - (basePt + 4.0) * 1.5) < 0.3, "ApplicationFontChange rescales panel text");
    QApplication::setFont(origFont);

    forestSettings.setValue("theme", "Round-Dark");
    forestSettings.sync();
    qApp->setStyleSheet(roundCss);
    qApp->setProperty("_forest_style_revision", qApp->property("_forest_style_revision").toInt() + 1);
    process();

    // Resetting panel 1 back to global clears its stylesheet and restores 100% sizes.
    panelSettings.remove("panel-1/size");
    panelSettings.remove("panel-1/text_size");
    panelSettings.sync();
    host.reload();
    process();
    EXPECT(frame(p1)->styleSheet().isEmpty() && p1->window()->height() == 36
           && firstIconSize(p1) == QSize(22, 22) && graphWidth(p1) == graphmonitorconfig::width_default
           && taskbarMinW(p1) == 40,
           "removing panel size restores global stylesheet and 100% sizes");

    panelSettings.clear();
    forestSettings.clear();
    qApp->setStyleSheet({});
}

void testTooltip()
{
    writePanel({{"quicklaunch", "quicklaunch-1"}, {"clock", "clock-1"}, {"clock", "clock-2"}});
    PanelHost host;
    host.setupPlug();
    host.panels().first()->window()->move(100, 100); // away from the pointer
    QCoreApplication::processEvents();
    const QList<QWidget *> items = widgets(host.panels().first());
    QWidget *a = items.at(1);
    QWidget *b = items.at(2);
    const auto label = []() -> QLabel * {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            if (QLabel *found = widget->isVisible() ? widget->findChild<QLabel *>("panelTooltip") : nullptr)
                return found;
        }
        return nullptr;
    };
    const auto enter = [](QWidget *widget) {
        QEnterEvent event(QPointF(1, 1), QPointF(1, 1), QPointF(1, 1));
        QCoreApplication::sendEvent(widget, &event);
    };
    const auto leave = [](QWidget *widget) {
        QEvent event(QEvent::Leave);
        QCoreApplication::sendEvent(widget, &event);
    };
    const auto wait = [](int ms) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < ms)
            QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 10);
    };
    a->setToolTip("first");
    b->setToolTip("second");

    enter(a);
    EXPECT(!label(), "delayed");
    wait(550);
    EXPECT(label() && label()->text() == "first", "shown after the delay");
    if (!label())
        return;
    QWindow *window = label()->window()->windowHandle();
    EXPECT(window->transientParent() == a->window()->windowHandle()
           && window->property("_q_waylandPopupAnchorRect").toRect() == panelAnchor(a, CenteredOnWidget).rect
           && window->flags().testFlag(Qt::WindowTransparentForInput), "anchored to the panel");
    a->setToolTip("first, but longer");
    EXPECT(label() && label()->text() == "first, but longer"
           && label()->window()->width() >= label()->sizeHint().width(), "follows its text");
    leave(a);
    EXPECT(!label(), "hidden at once");
    enter(b);
    EXPECT(label() && label()->text() == "second", "moves to the next one at once");

    QMouseEvent press(QEvent::MouseButtonPress, QPointF(1, 1), QPointF(1, 1), Qt::RightButton, Qt::RightButton, Qt::NoModifier);
    QCoreApplication::sendEvent(b, &press);
    b->setToolTip("changed");
    wait(550);
    EXPECT(!label(), "gone after a press");
    leave(b);
    wait(350);
    enter(a);
    EXPECT(!label(), "delayed again");
    a->setToolTip({});
    wait(550);
    EXPECT(!label(), "nothing without text");

    QHelpEvent help(QEvent::ToolTip, {}, {});
    b->setToolTip("second");
    QCoreApplication::sendEvent(b, &help);
    EXPECT(!QToolTip::isVisible(), "no Qt tooltip");

    enter(b);
    wait(550);
    EXPECT(label(), "shown");
    writePanel({{"clock", "clock-1"}});
    host.reload();
    EXPECT(!label(), "gone with its applet");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", home.filePath("data").toUtf8());
    qputenv("QT_QPA_PLATFORMTHEME", "forest"); // provides the icon search paths
    qputenv("QT_PLUGIN_PATH", FOREST_LIB_DIR);
    addIcon(home.filePath("data/icons/hicolor/48x48/apps/zzexisting.png"));
    QApplication app(argc, argv);

    writePanel({{"clock", "clock-1"}, {"separator", "separator-1"}, {"quicklaunch", "quicklaunch-1"}, {"clock", "clock-2"}});
    PanelHost host;
    host.setupPlug();
    EXPECT(shownApplets(*host.panels().first()) == 4, "every configured applet loads");

    writePanel({{"clock", "clock-2"}, {"systray", "systray-1"}, {"systray", "systray-2"}, {"missing", "missing-1"}});
    host.reload();
    EXPECT(shownApplets(*host.panels().first()) == 2, "reload skips duplicate single applets and missing plugins");

    testReload();
    testCornerPriorityRemap();
    testLayout(home);
    testVertical();
    testThemes();
    testThicknessFromContents();
    testThemeScaling();
    testPerPanelSize();
    testTooltip();
    testNewIcons(home);
    return foresttest::finish("panel_test");
}
