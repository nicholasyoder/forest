// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "dbus_fakes.h"

#include "services/services-app/systemtray/statusnotifierwatcher.h"
#include "systray.h"
#include "trayicon.h"

#include <forest-theme/foresttheme.h>

#include <QApplication>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QImage>
#include <QStyle>
#include <QTemporaryDir>
#include <QWheelEvent>

#include <memory>

using foresttest::FakeObject;
using foresttest::FakePeer;
using foresttest::processFor;
using foresttest::waitFor;

namespace {

constexpr char itemInterface[] = "org.kde.StatusNotifierItem";
QString iconPath;

// A tray app with one item, and a menu that can't be read: asking for it is all that's tested.
struct TrayApp {
    explicit TrayApp(const QString &name, const QString &path = "/StatusNotifierItem")
        : peer(name), path(path)
    {
        item.properties = {{"Status", "Active"}, {"Title", name}, {"IconName", iconPath}};
        menu.errors.insert("Introspect", QDBusError::AccessDenied);
        peer.bus().registerVirtualObject(path, &item);
        peer.bus().registerVirtualObject("/Menu", &menu);
    }

    void addMenu() { item.properties.insert("Menu", QVariant::fromValue(QDBusObjectPath("/Menu"))); }

    void registerItem()
    {
        QDBusMessage call = QDBusMessage::createMethodCall("org.kde.StatusNotifierWatcher", "/StatusNotifierWatcher",
                                                           "org.kde.StatusNotifierWatcher", "RegisterStatusNotifierItem");
        call << path;
        peer.bus().asyncCall(call);
    }

    void setStatus(const QString &status)
    {
        item.properties.insert("Status", status);
        QDBusMessage signal = QDBusMessage::createSignal(path, itemInterface, "NewStatus");
        signal << status;
        peer.bus().send(signal);
    }

    int menuRequests() const { return menu.count("Introspect"); }

    FakePeer peer;
    QString path;
    FakeObject item;
    FakeObject menu;
};

struct Tray {
    Tray()
    {
        panel.setObjectName("panel");
        auto *layout = new QHBoxLayout(&panel);
        layout->setContentsMargins(0, 0, 0, 0);
        tray = new systray(Qt::Horizontal, &panel);
        layout->addWidget(tray);
        layout->addStretch();
        panel.resize(400, 32);
        panel.show();
    }

    trayicon *icon(const QString &title) const
    {
        for (trayicon *icon : tray->findChildren<trayicon *>())
            if (icon->toolTip() == title && icon->isVisible())
                return icon;
        return nullptr;
    }

    QFrame panel;
    systray *tray;
};

void click(QWidget *widget, Qt::MouseButton button)
{
    const QPointF pos = widget->rect().center();
    QMouseEvent press(QEvent::MouseButtonPress, pos, widget->mapToGlobal(pos), button, button, Qt::NoModifier);
    QApplication::sendEvent(widget, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, pos, widget->mapToGlobal(pos), button, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(widget, &release);
}

void scroll(QWidget *widget, int delta)
{
    const QPointF pos = widget->rect().center();
    QWheelEvent event(pos, widget->mapToGlobal(pos), {}, {0, delta}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(widget, &event);
}

// The panel can start before services-app, which owns the watcher.
void testRegistration(std::unique_ptr<StatusNotifierWatcher> &watcher)
{
    Tray tray;
    processFor(50);
    watcher = std::make_unique<StatusNotifierWatcher>();
    watcher->setup();
    EXPECT(waitFor([&] { return watcher->isStatusNotifierHostRegistered(); }), "host registers once the watcher appears");

    // Qt only matches QSS when a widget is polished, so late icons once had no width.
    TrayApp late("late");
    late.registerItem();
    EXPECT(waitFor([&] { return tray.icon("late"); }), "item registered after startup shown");
    if (const trayicon *icon = tray.icon("late")) {
        EXPECT(waitFor([&] { return icon->width() >= 28; }), "late item has the theme's width");
        EXPECT(!icon->icon().isNull(), "late item has its icon");
    }

    // Ayatana items register an object path instead of using the default one.
    TrayApp other("other", "/org/ayatana/NotificationItem/other");
    other.registerItem();
    EXPECT(waitFor([&] { return tray.icon("other"); }), "item at its own path shown");
    other.registerItem();
    processFor(50);
    EXPECT(tray.tray->findChildren<trayicon *>().size() == 2, "registering twice changes nothing");

    // A panel reload finds the items that are already there.
    Tray second;
    EXPECT(waitFor([&] { return second.icon("late") && second.icon("other"); }), "existing items shown");

    late.peer.exit();
    EXPECT(waitFor([&] { return !tray.icon("late") && !second.icon("late"); }), "gone with its app");
    EXPECT(tray.icon("other"), "other items stay");
}

void testStatus()
{
    Tray tray;
    TrayApp app("app");
    app.item.properties.insert("Status", "Passive");
    app.registerItem();
    EXPECT(waitFor([&] { return !tray.tray->findChildren<trayicon *>().isEmpty(); }), "item added");
    processFor(100);
    EXPECT(!tray.icon("app"), "passive item hidden");
    app.setStatus("Active");
    EXPECT(waitFor([&] { return tray.icon("app"); }), "shown when active");
    app.setStatus("NeedsAttention");
    processFor(50);
    EXPECT(tray.icon("app"), "shown when it needs attention");
    app.setStatus("Passive");
    EXPECT(waitFor([&] { return !tray.icon("app"); }), "hidden again");
}

void testClicks()
{
    Tray tray;
    TrayApp app("app");
    app.addMenu();
    app.registerItem();
    TrayApp menuOnly("menu-only");
    menuOnly.addMenu();
    menuOnly.item.properties.insert("ItemIsMenu", true);
    menuOnly.registerItem();
    TrayApp noMenu("no-menu");
    noMenu.registerItem();
    EXPECT(waitFor([&] { return tray.icon("app") && tray.icon("menu-only") && tray.icon("no-menu"); }), "items shown");
    trayicon *icon = tray.icon("app");
    trayicon *menuOnlyIcon = tray.icon("menu-only");
    trayicon *noMenuIcon = tray.icon("no-menu");
    if (!icon || !menuOnlyIcon || !noMenuIcon)
        return;

    click(icon, Qt::LeftButton);
    EXPECT(waitFor([&] { return app.item.count("Activate") == 1; }), "left click activates");
    processFor(50);
    EXPECT(app.menuRequests() == 0, "no menu if that worked");
    app.item.errors.insert("Activate", QDBusError::UnknownMethod);
    click(icon, Qt::LeftButton);
    EXPECT(waitFor([&] { return app.menuRequests() == 1; }), "menu if the app can't activate");
    // As when the app is busy or gone; its menu wouldn't open either.
    app.item.errors.insert("Activate", QDBusError::NoReply);
    click(icon, Qt::LeftButton);
    EXPECT(waitFor([&] { return app.item.count("Activate") == 3; }), "activated again");
    processFor(50);
    EXPECT(app.menuRequests() == 1, "no menu without an answer");

    click(icon, Qt::RightButton);
    EXPECT(waitFor([&] { return app.menuRequests() == 2; }), "right click opens the menu");
    EXPECT(app.item.count("ContextMenu") == 0, "the app isn't asked to show it");
    click(icon, Qt::MiddleButton);
    EXPECT(waitFor([&] { return app.item.count("SecondaryActivate") == 1; }), "middle click");

    click(menuOnlyIcon, Qt::LeftButton);
    EXPECT(waitFor([&] { return menuOnly.menuRequests() == 1; }), "left click opens an ItemIsMenu item's menu");
    EXPECT(menuOnly.item.count("Activate") == 0, "ItemIsMenu item not activated");

    click(noMenuIcon, Qt::RightButton);
    EXPECT(waitFor([&] { return noMenu.item.count("ContextMenu") == 1; }), "app shows its own menu");

    // Touchpads send fractions of a wheel notch.
    scroll(icon, 60);
    processFor(50);
    EXPECT(app.item.count("Scroll") == 0, "half a notch");
    scroll(icon, 60);
    EXPECT(waitFor([&] { return app.item.count("Scroll") == 1; }), "a whole notch");
    EXPECT(app.item.calls.last().second == QVariantList({1, "vertical"}), "one step up");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    QApplication app(argc, argv);
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    qApp->setStyleSheet(foresttheme::stylesheet(dir, foresttheme::chain(dir, "Round-Dark"), {"forest", "shared"}));
    iconPath = home.filePath("icon.png");
    QImage image(22, 22, QImage::Format_ARGB32);
    image.fill(Qt::red);
    EXPECT(image.save(iconPath), "icon saved");

    std::unique_ptr<StatusNotifierWatcher> watcher;
    testRegistration(watcher);
    testStatus();
    testClicks();
    return foresttest::finish("systray_test");
}
