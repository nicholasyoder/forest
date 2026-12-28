// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbar_fakes.h"
#include "test.h"

#include "library/fstyleloader/fstyleloader.h"
#include "library/pluginutills/pluginloader.h"

#include "appindex.h"
#include "launcherentries.h"
#include "panelbutton.h"
#include "taskbarapplet.h"
#include "taskbarbutton.h"
#include "taskbarconfig.h"
#include "taskbarmodel.h"
#include "taskbarpreview.h"

#include <QApplication>
#include <QBoxLayout>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDropEvent>
#include <QEnterEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QWindow>
#include <QTemporaryDir>
#include <QTest>
#include <qpa/qplatformdrag.h>
#include <qpa/qwindowsysteminterface.h>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace {

QString screenshotDir()
{
    return qEnvironmentVariable("TASKBAR_SCREENSHOT_DIR");
}

void settle()
{
    for (int i = 0; i < 5; ++i) {
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
}

// Counts right clicks reaching the panel, which opens its own menu for them.
class Panel : public QFrame
{
public:
    explicit Panel(QWidget *parent = nullptr) : QFrame(parent)
    {
        setObjectName("panel");
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
    }

    int rightClicks = 0;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override { rightClicks += event->button() == Qt::RightButton; }
};

struct Fixture
{
    QTemporaryDir tmp;
    std::unique_ptr<AppIndex> index;
    std::unique_ptr<TaskbarModel> model;
    QWidget shell;
    Panel *panel;
    TaskbarApplet *applet;

    explicit Fixture(int width = 1000, Qt::Edge edge = Qt::BottomEdge, LauncherEntries *entries = nullptr)
    {
        QSettings settings("Forest", "Taskbar");
        settings.clear();
        settings.setValue(taskbarconfig::openpins, taskbarconfig::openpins_inplace);
        settings.sync();
        qputenv("XDG_DATA_HOME", tmp.path().toUtf8()); // so the files below count as installed
        for (const char *id : {"firefox", "libreoffice-writer", "system-file-manager", "utilities-terminal"}) {
            QByteArray extra = QByteArray("Icon=") + id + '\n';
            if (id == QLatin1String("firefox")) {
                extra += "Actions=new;broken;private;\n[Desktop Action new]\nName=New & Blank\nExec=touch "
                       + tmp.filePath("ran-new").toUtf8() + "\n[Desktop Action private]\nName=Private\nExec=touch "
                       + tmp.filePath("ran-private").toUtf8() + '\n';
            }
            QByteArray exec = "touch " + tmp.filePath(QString("ran-") + id).toUtf8();
            if (id == QLatin1String("firefox"))
                exec += " %U";
            writeEntry(tmp.filePath(QString("applications/%1.desktop").arg(id)), extra, exec);
        }
        index = std::make_unique<AppIndex>(QStringList{tmp.filePath("applications")});
        model = std::make_unique<TaskbarModel>(index.get());

        auto *layout = new QVBoxLayout(&shell);
        layout->setContentsMargins(0, 0, 0, 0);
        panel = new Panel;
        layout->addWidget(panel);
        PanelAppletContext context;
        context.appIndex = index.get();
        context.panelEdge = edge;
        context.orientation = edge == Qt::LeftEdge || edge == Qt::RightEdge ? Qt::Vertical : Qt::Horizontal;
        if (entries)
            entries->setModel(model.get());
        applet = new TaskbarApplet(model.get(), [](TaskbarWindow *w) { return static_cast<FakeWindow *>(w)->here; },
                                   context, nullptr, entries);
        static_cast<QBoxLayout *>(panel->layout())->addWidget(applet, 5);
        shell.setGeometry(100, 100, width, 40); // away from the pointer, which rests at 0,0
        shell.show();
        settle();
    }

    ~Fixture() { delete applet; } // before the model, as the host does

    std::unique_ptr<FakeWindow> open(const QString &appId, const QString &title = "Title")
    {
        auto window = std::make_unique<FakeWindow>(appId);
        window->setTitle(title);
        model->addWindow(window.get());
        settle();
        return window;
    }

    void setElsewhere(bool show)
    {
        configure(taskbarconfig::elsewhere, show ? taskbarconfig::elsewhere_pins : taskbarconfig::elsewhere_hide);
    }

    void configure(const char *key, const QVariant &value)
    {
        QSettings settings("Forest", "Taskbar");
        settings.setValue(key, value);
        settings.sync();
        applet->reloadSettings();
        settle();
    }

    QStringList pins() const
    {
        QSettings settings("Forest", "Taskbar");
        return taskbarconfig::readPins(settings);
    }

    // Whether a program that touches ran-<id> did run.
    bool ran(const char *id) const
    {
        const QString path = tmp.filePath(QString("ran-") + id);
        const bool done = waitFor([&] { return QFile::exists(path); });
        QFile::remove(path);
        return done;
    }

    // In layout order.
    QList<TaskbarButton *> buttons() const
    {
        settle();
        QList<TaskbarButton *> found;
        for (int i = 0; i < applet->layout()->count(); ++i) {
            if (auto *button = qobject_cast<TaskbarButton *>(applet->layout()->itemAt(i)->widget()))
                found.append(button);
        }
        EXPECT(applet->findChildren<TaskbarButton *>().size() == found.size(), "no stray buttons");
        return found;
    }

    // "key" for a pin, "key:title" for a window.
    QStringList shown() const
    {
        QStringList texts;
        for (TaskbarButton *button : buttons()) {
            texts << button->key().chopped(button->key().endsWith(".desktop") ? 8 : 0);
            if (button->property("running").toBool())
                texts.last() += ':' + button->findChild<TaskbarTitle *>()->title();
        }
        return texts;
    }
};

QString prop(QWidget *button, const char *name)
{
    return button->property(name).toString();
}

QColor colorAt(QWidget *widget, QPoint pos)
{
    return widget->grab().toImage().pixelColor(pos);
}

void hover(QWidget *widget, bool on)
{
    if (on) {
        QEnterEvent event(QPointF(5, 5), QPointF(5, 5), QPointF(5, 5));
        QApplication::sendEvent(widget, &event);
    } else {
        QEvent event(QEvent::Leave);
        QApplication::sendEvent(widget, &event);
    }
}

// The source tree's theme, not the installed one.
void applyRepoTheme(const QString &theme)
{
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    const QStringList chain = foresttheme::chain(dir, theme);
    QApplication::setStyle(new ForestOutlineStyle);
    QApplication::setPalette(foresttheme::palette(dir, chain, QApplication::style()->standardPalette()));
    qApp->setStyleSheet(foresttheme::stylesheet(dir, chain, {"forest", "shared"}));
    QIcon::setThemeName(theme.endsWith("Dark") ? "Papirus-Dark" : "Papirus-Light");
}

void testLayout()
{
    Fixture f;
    f.model->pin("firefox.desktop");
    f.model->pin("utilities-terminal.desktop");
    EXPECT(f.shown() == QStringList({"firefox", "utilities-terminal"}), "pins alone");
    TaskbarButton *pin = f.buttons().at(0);
    EXPECT(pin->findChild<QWidget *>("taskbarTitle")->isHidden(), "pin is icon-only");

    const auto x = f.open("mystery", "x");
    auto one = f.open("firefox", "one");
    const auto two = f.open("firefox", "two");
    EXPECT(f.shown() == QStringList({"firefox:one", "firefox:two", "utilities-terminal", "app:mystery:x"}),
           "windows sit at their pin");
    EXPECT(f.buttons().at(0) == pin && pin->findChild<QWidget *>("taskbarTitle")->isVisible(),
           "the pin's button became the first window's");
    TaskbarButton *second = f.buttons().at(1);
    one->close();
    one.reset();
    EXPECT(f.shown() == QStringList({"firefox:two", "utilities-terminal", "app:mystery:x"})
               && f.buttons().at(0) == second, "other window keeps its button");
    two->close();
    EXPECT(f.shown().first() == "firefox" && f.buttons().at(0) == second, "last window's button is the pin again");

    TaskbarButton *mystery = f.buttons().at(2);
    x->setAppId("libreoffice-writer");
    EXPECT(f.shown().last() == "libreoffice-writer:x" && f.buttons().at(2) == mystery,
           "a changed app_id keeps the button");
    x->setTitle("<b>renamed</b> & more");
    auto *title = mystery->findChild<TaskbarTitle *>();
    EXPECT(f.shown().last() == "libreoffice-writer:<b>renamed</b> & more" && title->textFormat() == Qt::PlainText,
           "title follows the window");
    f.model->pin("libreoffice-writer.desktop");
    f.model->moveApp("libreoffice-writer.desktop", "firefox.desktop");
    EXPECT(f.shown().first().startsWith("libreoffice-writer") && f.buttons().at(0) == mystery, "moved in place");
}

void testState()
{
    qApp->setStyleSheet("#taskbarButton { background: #101010; qproperty-progressSide: BottomEdge; }"
                        "#taskbarButton[active=\"true\"] { background: #202020; padding-left: 10px; }"
                        "#taskbarButton[minimized=\"true\"] { background: #303030; }"
                        "#taskbarButton[edge=\"top\"] { qproperty-progressSide: TopEdge; }"
                        "#taskbarButton[windows=\"0\"] { qproperty-iconSize: 30px 20px;"
                        "                                qproperty-badgeCorner: BottomLeftCorner; }"
                        "#taskbarProgress { min-height: 4px; max-height: 4px; }"
                        "#taskbarFace { margin: 6px; background: #404040; }"
                        "#taskbarButton[windows=\"many\"] #taskbarStack { background: #808080; }"
                        "#taskbarButton[active=\"true\"] #taskbarFace { background: #505050; }"
                        "#taskbarButton[hover=\"true\"] #taskbarFace { background: #606060; }"
                        "#taskbarButton[pressed=\"true\"] #taskbarFace { background: #707070; }");
    Fixture f;
    f.model->pin("firefox.desktop");
    TaskbarButton *button = f.buttons().at(0);
    for (const char *name : {"layout", "pinned", "running", "active", "minimized", "elsewhere", "urgent", "windows",
                             "edge", "hover", "pressed"})
        EXPECT(button->property(name).isValid(), name);
    EXPECT(prop(button, "layout") == "labelled" && prop(button, "pinned") == "true"
               && prop(button, "running") == "false" && prop(button, "windows") == "0"
               && prop(button, "edge") == "bottom", "pin state");
    EXPECT(button->iconSize() == QSize(30, 20) && button->badgeCorner() == Qt::BottomLeftCorner, "qproperty placement");

    auto *face = button->findChild<QWidget *>("taskbarFace");
    const auto faceColor = [&] {
        settle();
        return colorAt(button, face->geometry().bottomRight() - QPoint(8, 8));
    };
    const auto background = [&] {
        settle();
        return colorAt(button, button->rect().topRight() - QPoint(2, -2));
    };
    EXPECT(faceColor() == QColor("#404040") && background() == QColor("#101010"), "initial rules");
    const auto window = f.open("firefox");
    EXPECT(prop(button, "running") == "true" && prop(button, "windows") == "1", "running");
    auto *icon = button->findChild<QWidget *>("taskbarIcon");
    const int iconX = icon->x();
    window->setActivated(true);
    EXPECT(prop(button, "active") == "true" && background() == QColor("#202020"), "active rule");
    EXPECT(faceColor() == QColor("#505050"), "child follows the button's state");
    EXPECT(icon->x() == iconX + 10, "box model follows the state");
    hover(button, true);
    EXPECT(prop(button, "hover") == "true" && faceColor() == QColor("#606060"), "hover");
    QTest::mousePress(button, Qt::LeftButton);
    EXPECT(prop(button, "pressed") == "true" && faceColor() == QColor("#707070"), "pressed");
    QTest::mouseRelease(button, Qt::LeftButton, {}, QPoint(-5, -5));
    EXPECT(prop(button, "pressed") == "false" && window->calls.isEmpty(), "released outside: no click");
    hover(button, false);
    EXPECT(faceColor() == QColor("#505050"), "hover ends");
    window->setActivated(false);
    window->setMinimized(true);
    EXPECT(prop(button, "minimized") == "true" && background() == QColor("#303030"), "minimized rule");
    window->setMinimized(false);
    EXPECT(background() == QColor("#101010") && icon->x() == iconX, "back to normal");

    struct Counter : QObject
    {
        int count = 0;
        bool eventFilter(QObject *, QEvent *event) override
        {
            count += event->type() == QEvent::StyleChange;
            return false;
        }
    } counter;
    button->installEventFilter(&counter);
    window->setTitle("other");
    window->setMinimized(false);
    f.applet->onPanelEdgeChanged(Qt::BottomEdge, Qt::Horizontal);
    EXPECT(counter.count == 0, "no repolish without a change");

    auto *bar = button->findChild<QWidget *>("taskbarProgress");
    TaskbarButtonState state;
    state.progress = 50;
    state.windows = 2;
    button->setState(state);
    settle();
    EXPECT(face->geometry() == button->contentsRect() && colorAt(button, button->contentsRect().bottomRight() - QPoint(2, 10))
               == QColor("#808080") && faceColor() == QColor("#404040"), "second card behind the first");
    EXPECT(bar->geometry().bottom() == button->contentsRect().bottom()
               && bar->width() == button->contentsRect().width(), "progress along the bottom");
    counter.count = 0;
    f.applet->onPanelEdgeChanged(Qt::TopEdge, Qt::Horizontal);
    settle();
    EXPECT(counter.count == 1 && prop(button, "edge") == "top"
               && bar->geometry().top() == button->contentsRect().top(), "progress follows the edge");
    button->setState({});
    f.applet->onPanelEdgeChanged(Qt::LeftEdge, Qt::Vertical);
    settle();
    EXPECT(prop(button, "edge") == "left" && button->findChild<QWidget *>("taskbarTitle")->isHidden(),
           "no titles on a vertical panel");
    EXPECT(button->findChild<QWidget *>("taskbarBadge")->isHidden()
               && button->findChild<QWidget *>("taskbarProgress")->isHidden(), "no badge or progress by itself");
    qApp->setStyleSheet({});
}

void testClicks()
{
    Fixture f;
    const auto ran = [&](const char *id) { return f.ran(id); };
    f.model->pin("firefox.desktop");
    QTest::mouseClick(f.buttons().at(0), Qt::LeftButton);
    EXPECT(ran("firefox"), "click launches an idle pin");
    QTest::mouseClick(f.buttons().at(0), Qt::RightButton);
    EXPECT(f.panel->rightClicks == 1 && !QApplication::activePopupWidget(), "pin's right click left to the panel");
    EXPECT(f.applet->contextMenuAnchor(f.buttons().at(0)) == f.buttons().at(0)
               && !f.applet->contextMenuAnchor(f.applet), "panel menu anchored on the pin");
    QTest::mouseClick(f.applet, Qt::RightButton, {}, f.applet->rect().center());
    EXPECT(f.panel->rightClicks == 2, "so is one on empty space");

    auto window = f.open("firefox");
    window->setActivated(true);
    QTest::mouseClick(f.buttons().at(0), Qt::LeftButton);
    EXPECT(window->calls == QStringList{"activate"}, "click activates, even when focused");
    QTest::mouseClick(f.buttons().at(0), Qt::MiddleButton);
    EXPECT(ran("firefox") && window->calls.size() == 1, "middle click launches another");

    const auto unknown = f.open("mystery");
    QTest::mouseClick(f.buttons().at(1), Qt::MiddleButton);
    EXPECT(unknown->calls.isEmpty(), "nothing to launch for an unmatched window");

    window->here = false;
    f.setElsewhere(true);
    TaskbarButton *pin = f.buttons().at(0);
    EXPECT(prop(pin, "elsewhere") == "true" && prop(pin, "running") == "false" && prop(pin, "windows") == "0",
           "elsewhere state");
    window->calls.clear();
    QTest::mouseClick(pin, Qt::LeftButton);
    EXPECT(window->calls == QStringList{"activate"}, "click switches to the window elsewhere");
    QTest::mouseClick(pin, Qt::RightButton);
    EXPECT(f.panel->rightClicks == 3, "no window menu for it");
    f.setElsewhere(false);
    EXPECT(prop(pin, "elsewhere") == "false" && !pin->target(), "ignored again");
}

QStringList texts(const QMenu *menu)
{
    QStringList texts;
    for (const QAction *action : menu ? menu->actions() : QList<QAction *>())
        texts << (action->isSeparator() ? "-" : action->text());
    return texts;
}

void trigger(const QMenu *menu, const QString &text)
{
    const qsizetype index = texts(menu).indexOf(text);
    EXPECT(index >= 0, qPrintable("menu has " + text));
    if (index >= 0)
        menu->actions().at(index)->trigger();
}

void testMenu()
{
    Fixture f;
    auto window = f.open("firefox");
    const auto openMenu = [&](int button = 0) {
        QTest::mouseClick(f.buttons().at(button), Qt::RightButton);
        return qobject_cast<QMenu *>(QApplication::activePopupWidget());
    };
    const auto choose = [&](const QString &text) {
        QMenu *menu = openMenu();
        trigger(menu, text);
        if (menu)
            menu->close();
        settle();
    };
    QMenu *menu = openMenu();
    EXPECT(texts(menu) == QStringList({"New && Blank", "Private", "-", "Raise", "Maximize", "Demaximize", "Minimize",
                                       "Pin to Taskbar", "Close"}), "window menu");
    menu->close();
    for (const char *text : {"Raise", "Maximize", "Demaximize", "Minimize", "Close"})
        choose(text);
    EXPECT(window->calls == QStringList({"activate", "maximize", "demaximize", "minimize", "close"}), "actions routed");
    EXPECT(f.panel->rightClicks == 0, "panel menu not opened too");
    choose("New && Blank");
    EXPECT(f.ran("new"), "desktop action runs");

    TaskbarButton *button = f.buttons().at(0);
    choose("Pin to Taskbar");
    EXPECT(f.pins() == QStringList{"firefox.desktop"} && prop(button, "pinned") == "true", "pinned");
    choose("Unpin from Taskbar");
    EXPECT(f.pins().isEmpty() && f.buttons() == QList{button}, "unpinned, window stays");

    const auto unknown = f.open("mystery");
    menu = openMenu(1);
    EXPECT(texts(menu) == QStringList({"Raise", "Maximize", "Demaximize", "Minimize", "Close"}),
           "unmatched window can't be pinned");
    menu->close();

    menu = openMenu();
    window->close();
    window.reset();
    settle();
    EXPECT(menu && !menu->isVisible(), "menu closes with its window");
}

// What the panel adds to its own menu.
void testPanelMenu()
{
    Fixture f;
    f.model->pin("firefox.desktop");
    f.model->pin("utilities-terminal.desktop");
    const auto fill = [&](QMenu &menu, QWidget *target) {
        menu.addAction("Panel Settings");
        f.applet->populateContextMenu(&menu, target);
        return texts(&menu);
    };
    QMenu firefox;
    EXPECT(fill(firefox, f.buttons().at(0)->findChild<QWidget *>("taskbarIcon"))
               == QStringList({"New && Blank", "Private", "-", "Panel Settings", "-", "Unpin from Taskbar"}),
           "actions first, unpin last");
    trigger(&firefox, "Private");
    EXPECT(f.ran("private"), "desktop action runs");
    QMenu terminal;
    EXPECT(fill(terminal, f.buttons().at(1)) == QStringList({"Panel Settings", "-", "Unpin from Taskbar"}), "no actions");
    QMenu empty;
    EXPECT(fill(empty, f.applet) == QStringList{"Panel Settings"}, "nothing for empty space");
    trigger(&firefox, "Unpin from Taskbar");
    EXPECT(f.shown() == QStringList{"utilities-terminal"}, "unpinned");
}

void testDrops()
{
    Fixture f;
    f.model->pin("firefox.desktop");
    f.model->pin("utilities-terminal.desktop");
    const auto window = f.open("mystery");
    // Returns whether the drop was taken.
    const auto drop = [&](const QStringList &files, QPoint pos, Qt::DropActions actions = Qt::CopyAction | Qt::MoveAction) {
        QMimeData data;
        QList<QUrl> urls;
        for (const QString &file : files)
            urls << QUrl(file.contains(':') ? file : "file://" + f.tmp.filePath(file));
        data.setUrls(urls);
        QDragEnterEvent enter(QPointF(pos), actions, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(f.applet, &enter);
        QDragMoveEvent move(QPointF(pos), actions, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(f.applet, &move);
        if (!move.isAccepted()) {
            QDragLeaveEvent leave;
            QApplication::sendEvent(f.applet, &leave);
            return false;
        }
        EXPECT(move.dropAction() == Qt::CopyAction, "never moves the file");
        QDropEvent event(pos, actions, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(f.applet, &event);
        settle();
        return event.isAccepted() && event.dropAction() == Qt::CopyAction;
    };
    const QString writer = "applications/libreoffice-writer.desktop";
    writeEntry(f.tmp.filePath("own/custom.desktop"));
    writeEntry(f.tmp.filePath("text.txt"));
    const QPoint end = f.applet->rect().center();
    for (const QStringList &files : {QStringList{}, {"text.txt"}, {writer, "text.txt"}, {"gone.desktop"},
                                     {"https://example.org/x.desktop"}})
        EXPECT(!drop(files, end), qPrintable("rejected: " + files.join(' ')));
    EXPECT(!drop({writer}, end, Qt::MoveAction), "move-only drag rejected");
    EXPECT(f.pins().size() == 2, "nothing pinned");

    const QRect second = f.buttons().at(1)->geometry();
    EXPECT(drop({writer, "own/custom.desktop"}, second.center() - QPoint(3, 0)), "accepted");
    const QString custom = f.tmp.filePath("own/custom.desktop");
    EXPECT(f.pins() == QStringList({"firefox.desktop", "libreoffice-writer.desktop", custom, "utilities-terminal.desktop"}),
           "dropped between pins");
    drop({"applications/system-file-manager.desktop"}, f.buttons().at(4)->geometry().center());
    EXPECT(f.pins().last() == "system-file-manager.desktop" && f.pins().size() == 5, "on a window: end of the pins");
    drop({"applications/firefox.desktop"}, end);
    EXPECT(f.pins().last() == "firefox.desktop" && f.pins().size() == 5, "an existing pin moves");
}

void testRecentMenu()
{
    Fixture f;
    const QString data = f.tmp.path();
    const QString first = f.tmp.filePath("docs/a & b.txt");
    const QString second = f.tmp.filePath("work/notes.txt");
    const QString third = f.tmp.filePath("home/notes.txt");
    for (const QString &path : {first, second, third})
        writeFile(path);
    f.model->pin("firefox.desktop");
    f.model->pin("utilities-terminal.desktop");
    const auto window = f.open("firefox");
    const auto other = f.open("mystery");
    const auto openMenu = [&](int button) {
        QTest::mouseClick(f.buttons().at(button), Qt::RightButton);
        return qobject_cast<QMenu *>(QApplication::activePopupWidget());
    };
    const auto recent = [](const QMenu *menu) -> QMenu * {
        for (const QAction *action : menu->actions()) {
            if (action->text() == "Recent files")
                return action->menu();
        }
        return nullptr;
    };
    QMenu *menu = openMenu(0);
    EXPECT(!recent(menu), "no submenu without the file");
    menu->close();

    writeFile(data + "/recently-used.xbel",
              xbel(bookmark(href(first), 3, "firefox", "'firefox %u'")
                   + bookmark(href(second), 2, "firefox", "'firefox %u'")
                   + bookmark(href(third), 1, "firefox", "'firefox %u'")
                   + bookmark(href(third), 4, "utilities-terminal", "'x %u'")));
    menu = openMenu(0);
    EXPECT(texts(menu).mid(0, 4) == QStringList({"New && Blank", "Private", "Recent files", "-"}),
           "beside the desktop actions");
    EXPECT(texts(recent(menu)) == QStringList({"a && b.txt", "notes.txt — work", "notes.txt — home"}),
           "escaped, newest first, same names told apart");
    QFile::remove(first); // so that touching it shows it was passed
    recent(menu)->actions().at(0)->trigger();
    menu->close();
    EXPECT(f.ran("firefox"), "launches the app");
    EXPECT(waitFor([&] { return QFile::exists(first); }), "with the file");

    menu = openMenu(2);
    EXPECT(!recent(menu), "none for an unmatched window");
    menu->close();

    QMenu panelMenu;
    panelMenu.addAction("Panel Settings");
    f.applet->populateContextMenu(&panelMenu, f.buttons().at(1));
    EXPECT(texts(&panelMenu) == QStringList({"Panel Settings", "-", "Unpin from Taskbar"}),
           "an app that takes no files has none");

    window->close();
    settle();
    QMenu firefox;
    firefox.addAction("Panel Settings");
    f.applet->populateContextMenu(&firefox, f.buttons().at(0));
    f.applet->populateContextMenu(&firefox, f.buttons().at(0));
    EXPECT(recent(&firefox) && firefox.findChildren<QMenu *>().size() == 1, "in the panel's menu, one submenu");
}

void mouse(QEvent::Type type, TaskbarButton *button, QPoint appletPos, Qt::MouseButton changed, Qt::MouseButtons held)
{
    const QPoint pos = button->mapFromParent(appletPos);
    QMouseEvent event(type, pos, button->mapToGlobal(pos), changed, held, Qt::NoModifier);
    QApplication::sendEvent(button, &event);
}

void testReordering()
{
    Fixture f;
    for (const char *id : {"firefox", "utilities-terminal", "system-file-manager"})
        f.model->pin(QString(id) + ".desktop");
    auto one = f.open("utilities-terminal", "1");
    const auto two = f.open("utilities-terminal", "2");
    const auto x = f.open("x", "x");
    auto y = f.open("y", "y");
    const QStringList original = f.shown();
    EXPECT(original == QStringList({"firefox", "utilities-terminal:1", "utilities-terminal:2", "system-file-manager",
                                    "app:x:x", "app:y:y"}), "initial order");
    const QStringList pins = f.pins();

    TaskbarButton *dragged = nullptr;
    const auto press = [&](int index) {
        dragged = f.buttons().at(index);
        mouse(QEvent::MouseButtonPress, dragged, dragged->geometry().center(), Qt::LeftButton, Qt::LeftButton);
    };
    const auto moveTo = [&](QPoint pos) {
        mouse(QEvent::MouseMove, dragged, pos, Qt::NoButton, Qt::LeftButton);
        settle();
    };
    const auto release = [&] {
        mouse(QEvent::MouseButtonRelease, dragged, dragged->geometry().center(), Qt::LeftButton, Qt::NoButton);
        settle();
    };
    const auto center = [&](int index) { return f.buttons().at(index)->geometry().center(); };
    const auto calls = [&] { return one->calls + two->calls + x->calls + y->calls; };

    press(4);
    moveTo(center(4) + QPoint(QApplication::startDragDistance() - 1, 0));
    release();
    EXPECT(x->calls == QStringList{"activate"} && f.shown() == original, "a wobbly click is a click");
    x->calls.clear();

    // Steps through every pixel, so a swap that isn't stable would show.
    press(0);
    const int startX = center(0).x();
    int swaps = 0;
    QStringList order = f.shown();
    for (int px = startX; px < f.buttons().at(3)->geometry().right(); ++px) {
        mouse(QEvent::MouseMove, dragged, QPoint(px, 200), Qt::NoButton, Qt::LeftButton);
        if (f.shown() != order)
            ++swaps;
        order = f.shown();
    }
    EXPECT(swaps == 2 && order.mid(0, 4) == QStringList({"utilities-terminal:1", "utilities-terminal:2",
                                                         "system-file-manager", "firefox"}), "one swap per app");
    EXPECT(f.pins() == pins, "not saved yet");
    moveTo(f.applet->rect().topRight());
    EXPECT(f.shown() == order, "stops at the end of the pins");
    release();
    EXPECT(f.pins() == QStringList({"utilities-terminal.desktop", "system-file-manager.desktop", "firefox.desktop"}),
           "saved on drop");
    EXPECT(!QFile::exists(f.tmp.filePath("ran-firefox")) && calls().isEmpty(), "no click");

    press(1);
    moveTo(center(0) - QPoint(1, 0));
    EXPECT(f.shown() == order, "windows of one app keep their order");
    moveTo(center(3));
    EXPECT(f.shown().mid(0, 4) == QStringList({"system-file-manager", "utilities-terminal:1", "utilities-terminal:2",
                                              "firefox"}), "but move together");
    one->close();
    one.reset();
    EXPECT(f.shown().mid(0, 3) == QStringList({"system-file-manager", "utilities-terminal:2", "firefox"}),
           "another window closes meanwhile");
    const auto z = f.open("z", "z");
    f.model->unpin("system-file-manager.desktop");
    one = f.open("firefox", "1");
    moveTo(QPoint(f.applet->width(), 0));
    release();
    EXPECT(f.shown() == QStringList({"firefox:1", "utilities-terminal:2", "app:x:x", "app:y:y", "app:z:z"}),
           "drop after more changes");
    EXPECT(f.pins() == QStringList({"firefox.desktop", "utilities-terminal.desktop"}) && calls().isEmpty(), "saved");

    press(3);
    moveTo(QPoint(0, 0));
    EXPECT(f.shown().mid(2) == QStringList({"app:y:y", "app:x:x", "app:z:z"}), "unpinned stay after the pins");
    y->close();
    y.reset();
    EXPECT(f.shown().mid(2) == QStringList({"app:x:x", "app:z:z"}), "dragged window closes");
    y = f.open("y", "y");
    EXPECT(f.shown().last() == "app:y:y", "and is forgotten");

    const QStringList before = f.shown();
    const QStringList beforePins = f.pins();
    const auto interrupted = [&](const char *what, const std::function<void()> &interrupt) {
        press(0);
        moveTo(center(1) + QPoint(5, 0));
        EXPECT(f.shown() != before, "dragging");
        interrupt();
        settle();
        EXPECT(f.shown() == before, what);
        moveTo(center(1) + QPoint(5, 0));
        release();
        EXPECT(f.shown() == before && f.pins() == beforePins && calls().isEmpty(), "nothing done on release");
        EXPECT(prop(dragged, "pressed") == "false", "not stuck pressed");
    };
    interrupted("lost grab", [&] { hover(dragged, false); });
    interrupted("missed release", [&] { mouse(QEvent::MouseMove, dragged, center(0), Qt::NoButton, Qt::NoButton); });
    interrupted("other button", [&] {
        mouse(QEvent::MouseButtonPress, dragged, center(0), Qt::RightButton, Qt::LeftButton | Qt::RightButton);
        mouse(QEvent::MouseButtonRelease, dragged, center(0), Qt::RightButton, Qt::LeftButton);
        EXPECT(!QApplication::activePopupWidget(), "no menu");
    });
    press(0);
    moveTo(center(1) + QPoint(5, 0));
    QTest::keyClick(&f.shell, Qt::Key_Escape);
    release();
    EXPECT(f.shown() != before, "Escape is harmless");

    f.applet->onPanelEdgeChanged(Qt::LeftEdge, Qt::Vertical);
    f.shell.resize(60, 600);
    settle();
    const QStringList vertical = f.shown();
    press(1);
    moveTo(QPoint(500, center(0).y() - 1));
    release();
    EXPECT(f.shown().at(0) == vertical.at(1), "vertical panel");
}

QWidget *previewPopup()
{
    settle();
    QWidget *found = nullptr;
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        if (widget->objectName() == "taskbarPreview" && widget->isVisible()) {
            EXPECT(!found, "one preview at a time");
            found = widget;
        }
    }
    return found;
}

QImage frame(int width, int height, QColor color)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(color);
    return image;
}

void testPreview()
{
    Fixture f;
    f.model->pin("firefox.desktop");
    const auto one = f.open("utilities-terminal", "First window");
    auto two = f.open("mystery", "Second window");
    const auto plain = f.open("mystery", "Not capturable");
    one->capturable = two->capturable = true;
    const auto button = [&](int i) { return f.buttons().at(i); };
    const auto open = [&] { return waitFor([] { return previewPopup() != nullptr; }, 2000); };
    const auto closed = [&] { return waitFor([] { return !previewPopup(); }, 2000); };
    const auto image = [](QWidget *popup) { return popup->findChild<QLabel *>("taskbarPreviewImage")->pixmap(); };

    hover(button(0), true);
    QTest::qWait(550);
    EXPECT(!previewPopup(), "none for a pin");
    hover(button(0), false);
    hover(button(1), true);
    QTest::qWait(200);
    EXPECT(!one->capture, "waits a moment");
    hover(button(1), false);
    QTest::qWait(400);
    EXPECT(!one->capture, "left too early");

    hover(button(1), true);
    EXPECT(waitFor([&] { return !one->capture.isNull(); }), "captures");
    EXPECT(one->capture->requests == 1 && one->capture->maxSize == QSize(250, 156) && !previewPopup(),
           "waits for the first frame");
    emit one->capture->frameReady(frame(200, 100, Qt::red));
    QPointer<QWidget> shown = previewPopup();
    EXPECT(shown && image(shown).size() == QSize(200, 100), "live image");
    if (!shown)
        return;
    EXPECT(shown->findChild<TaskbarTitle *>("taskbarPreviewTitle")->title() == "First window", "title");
    EXPECT(waitFor([&] { return one->capture->requests == 2; }), "asks for more");
    emit one->capture->frameReady(frame(200, 100, Qt::blue));
    EXPECT(previewPopup() == shown && image(shown).toImage().pixelColor(5, 5) == QColor(Qt::blue), "updated in place");
    QTest::qWait(300);
    EXPECT(one->capture->requests == 3, "live rate");
    emit one->capture->frameReady(frame(200, 100, Qt::blue));
    QTest::qWait(350);
    EXPECT(one->capture->requests == 3, "slower while nothing changes");
    EXPECT(waitFor([&] { return one->capture->requests == 4; }, 1000) && previewPopup() == shown, "but goes on");
    QPointer<FakeCapture> capture = one->capture;
    emit capture->frameReady(frame(100, 150, Qt::green));
    EXPECT(previewPopup() != shown && image(previewPopup()).size() == QSize(100, 150) && capture == one->capture,
           "new popup for a new size, same capture");
    settle();
    EXPECT(!shown, "old one deleted");

    shown = previewPopup();
    hover(button(1), false);
    hover(button(2), true);
    EXPECT(two->capture && !capture && previewPopup() == shown, "switches at once, keeping the old one until ready");
    emit two->capture->failed();
    EXPECT(previewPopup() != shown && image(previewPopup()).deviceIndependentSize().width() <= 120, "icon if it fails");
    hover(button(2), false);
    hover(button(3), true);
    EXPECT(previewPopup() && previewPopup()->findChild<TaskbarTitle *>("taskbarPreviewTitle")->title() == "Not capturable",
           "or if it can't be captured");
    hover(button(3), false);
    hover(button(1), true);
    EXPECT(waitFor([&] { return previewPopup() && previewPopup()->findChild<TaskbarTitle *>()->title() == "First window"; }),
           "or if the first frame is late");
    emit one->capture->frameReady(frame(200, 100, Qt::red));
    EXPECT(image(previewPopup()).size() == QSize(200, 100), "replaced by a late frame");

    hover(previewPopup(), true);
    hover(button(1), false);
    QTest::qWait(1000);
    EXPECT(previewPopup(), "stays while the pointer is on it");
    hover(previewPopup(), false);
    EXPECT(closed() && (settle(), !one->capture), "closes once left");

    const auto show = [&](int index, const std::unique_ptr<FakeWindow> &window) {
        hover(button(index), false);
        hover(button(index), true);
        EXPECT(waitFor([&] { return !window->capture.isNull(); }), "capture started");
        if (window->capture)
            emit window->capture->frameReady(frame(200, 100, Qt::red));
        QWidget *popup = previewPopup();
        EXPECT(popup, "shown again");
        return popup ? popup->findChild<QFrame *>("taskbarPreviewItem") : nullptr;
    };
    QTest::mouseClick(show(1, one), Qt::LeftButton);
    EXPECT(one->calls == QStringList{"activate"} && !previewPopup(), "click raises the window");
    QTest::mouseClick(show(1, one)->findChild<QPushButton *>("taskbarPreviewClose"), Qt::LeftButton);
    EXPECT(one->calls == QStringList({"activate", "close"}) && !previewPopup(), "close button");
    show(1, one);
    QTest::mouseClick(button(1), Qt::LeftButton);
    EXPECT(one->calls.last() == "activate" && !previewPopup(), "button click closes it");
    show(1, one);
    QTest::mouseClick(button(1), Qt::RightButton);
    EXPECT(!previewPopup() && QApplication::activePopupWidget(), "so does its menu");
    QApplication::activePopupWidget()->close();
    show(1, one);
    previewPopup()->close();
    settle();
    EXPECT(!one->capture, "capture ends with the popup");
    show(1, one);
    mouse(QEvent::MouseButtonPress, button(1), button(1)->geometry().center(), Qt::LeftButton, Qt::LeftButton);
    mouse(QEvent::MouseMove, button(1), button(1)->geometry().center() + QPoint(40, 0), Qt::NoButton, Qt::LeftButton);
    EXPECT(!previewPopup(), "a drag closes it");
    mouse(QEvent::MouseButtonRelease, button(1), button(1)->geometry().center(), Qt::LeftButton, Qt::NoButton);
    show(2, two);
    two->close();
    two.reset();
    EXPECT(!previewPopup(), "closes with its window");
    EXPECT(open() == false, "for good");

    show(1, one);
    f.configure(taskbarconfig::previewsize, 400);
    f.configure(taskbarconfig::showpreviews, false);
    EXPECT(!previewPopup(), "turned off");
    hover(button(1), false);
    hover(button(1), true);
    QTest::qWait(550);
    EXPECT(!one->capture, "stays off");
    f.configure(taskbarconfig::showpreviews, true);
    show(1, one);
    EXPECT(one->capture && one->capture->maxSize == QSize(400, 250), "configured size");
}

QList<TaskbarPreviewItem *> previewItems()
{
    QWidget *popup = previewPopup();
    auto items = popup ? popup->findChildren<TaskbarPreviewItem *>() : QList<TaskbarPreviewItem *>();
    std::sort(items.begin(), items.end(), [popup](QWidget *a, QWidget *b) {
        const QPoint posA = a->mapTo(popup, QPoint());
        const QPoint posB = b->mapTo(popup, QPoint());
        return std::pair(posA.y(), posA.x()) < std::pair(posB.y(), posB.x());
    });
    return items;
}

// Titles in the strip or list.
QStringList previewTitles()
{
    QStringList titles;
    for (TaskbarPreviewItem *item : previewItems())
        titles << item->findChild<TaskbarTitle *>()->title();
    return titles;
}

QString previewView()
{
    const auto items = previewItems();
    return items.isEmpty() ? QString() : prop(items.first(), "view");
}

void clickPreviewClose(int index)
{
    QTest::mouseClick(previewItems().at(index)->findChild<QPushButton *>("taskbarPreviewClose"), Qt::LeftButton);
}

// A drag as the platform plugin delivers it, over the applet's window.
struct Drag
{
    Fixture &f;
    QMimeData data;
    Qt::DropActions actions = Qt::CopyAction | Qt::MoveAction;

    explicit Drag(Fixture &f, const QString &url = "file:///tmp/text.txt") : f(f) { data.setUrls({QUrl(url)}); }

    // Over a point in the applet's coordinates; what the source is told.
    QPlatformDragQtResponse move(QPoint pos)
    {
        return QWindowSystemInterface::handleDrag(f.shell.windowHandle(), &data,
                                                  f.applet->mapTo(&f.shell, pos), actions, Qt::LeftButton, {});
    }
    QPlatformDragQtResponse over(int button, QPoint offset = {})
    {
        return move(f.buttons().at(button)->geometry().center() + offset);
    }
    void leave()
    {
        QWindowSystemInterface::handleDrag(f.shell.windowHandle(), nullptr, {}, Qt::IgnoreAction, Qt::NoButton, {});
    }
    bool drop(int button)
    {
        const QPoint pos = f.applet->mapTo(&f.shell, f.buttons().at(button)->geometry().center());
        return QWindowSystemInterface::handleDrop(f.shell.windowHandle(), &data, pos, actions, Qt::NoButton, {})
            .isAccepted();
    }
};

void testDragHover()
{
    Fixture f;
    f.model->pin("utilities-terminal.desktop");
    const auto one = f.open("firefox", "one");
    auto two = f.open("mystery", "two");
    // Buttons: the idle pin, one, two.
    {
        Drag drag(f);
        EXPECT(!drag.over(1).isAccepted(), "a file is refused");
        QTest::qWait(350);
        EXPECT(!drag.over(1, {3, 0}).isAccepted(), "still refused on later moves");
        EXPECT(one->calls.isEmpty(), "not at once");
        QTest::qWait(350);
        EXPECT(one->calls == QStringList{"activate"}, "resting raises; moves within don't restart");
        drag.over(1, {-3, 0});
        QTest::qWait(750);
        EXPECT(one->calls.size() == 1, "once per visit");

        drag.over(2);
        QTest::qWait(400);
        drag.over(1);
        QTest::qWait(400);
        EXPECT(one->calls.size() == 1 && two->calls.isEmpty(), "another button restarts the timer");
        QTest::qWait(350);
        EXPECT(one->calls.size() == 2 && two->calls.isEmpty(), "and raises only that one");

        drag.over(2);
        drag.leave();
        QTest::qWait(750);
        EXPECT(two->calls.isEmpty(), "leaving cancels");

        drag.over(2);
        EXPECT(!drag.drop(2), "a drop that comes anyway is refused");
        QTest::qWait(750);
        EXPECT(two->calls.isEmpty() && f.pins().size() == 1, "dropping cancels");
        drag.leave();

        drag.over(0);
        QTest::qWait(750);
        EXPECT(one->calls.size() == 2 && two->calls.isEmpty() && !f.ran("utilities-terminal") , "idle pin does nothing");

        drag.over(2);
        two->close();
        two.reset();
        settle();
        QTest::qWait(750); // must not touch the gone button or window
        drag.leave();
    }
    {
        Drag drag(f);
        drag.data.clear();
        drag.data.setText("some text");
        drag.actions = Qt::CopyAction;
        EXPECT(!drag.over(1).isAccepted(), "text is refused too");
        QTest::qWait(750);
        EXPECT(one->calls.size() == 3, "and raises");
        drag.leave();
    }
    {
        Drag drag(f, "file://" + f.tmp.filePath("applications/libreoffice-writer.desktop"));
        const auto response = drag.over(1);
        EXPECT(response.isAccepted() && response.acceptedAction() == Qt::CopyAction, ".desktop accepted");
        QTest::qWait(750);
        EXPECT(one->calls.size() == 3, ".desktop drags don't raise");
        EXPECT(drag.over(0).isAccepted(), "accepted on later moves");
        EXPECT(drag.drop(0) && f.pins().size() == 2, "and pins on drop");
    }
    const auto three = f.open("firefox", "three");
    f.configure(taskbarconfig::grouped, true);
    three->setActivated(true);
    three->setActivated(false);
    one->calls.clear();
    Drag drag(f);
    drag.over(f.shown().indexOf("firefox:three"));
    QTest::qWait(750);
    drag.leave();
    EXPECT(three->calls == QStringList{"activate"} && one->calls.isEmpty() && !previewPopup(),
           "grouped: the most recently used window, without the preview");
}

// Entries fed by a fake app over a private bus.
struct Launchers
{
    PrivateBus bus;
    LauncherEntries entries{bus.connection("entries")};
    QDBusConnection app = bus.connection("app");
    int changes = 0;

    Launchers()
    {
        QObject::connect(&entries, &LauncherEntries::changed, &entries, [this] { ++changes; });
    }

    void report(const char *id, const QVariantMap &properties)
    {
        const int before = changes;
        PrivateBus::report(app, QString("application://%1.desktop").arg(id), properties);
        EXPECT(waitFor([&] { return changes > before; }), "reported");
        settle();
    }
};

QString badge(TaskbarButton *button)
{
    auto *label = button->findChild<QLabel *>("taskbarBadge");
    return label->isHidden() ? QString() : label->text();
}

int progress(TaskbarButton *button)
{
    auto *bar = button->findChild<QProgressBar *>("taskbarProgress");
    return bar->isHidden() ? -1 : bar->value();
}

// "badge/progress/urgent" for each button.
QStringList extras(const Fixture &f)
{
    QStringList texts;
    for (TaskbarButton *button : f.buttons()) {
        texts << QString("%1/%2/%3").arg(badge(button)).arg(progress(button))
                     .arg(button->property("urgent").toBool() ? "!" : "");
    }
    return texts;
}

void testGroupedLayout()
{
    Fixture f;
    f.model->pin("firefox.desktop");
    f.model->pin("utilities-terminal.desktop");
    auto one = f.open("firefox", "one");
    auto two = f.open("firefox", "two");
    const auto x = f.open("mystery", "x");
    EXPECT(f.buttons().size() == 4 && prop(f.buttons().at(0), "layout") == "labelled", "labelled by default");

    TaskbarButton *kept = f.buttons().at(0);
    f.configure(taskbarconfig::grouped, true);
    QList<TaskbarButton *> buttons = f.buttons();
    EXPECT(buttons.size() == 3 && buttons.at(0) == kept, "one button per app, live");
    for (TaskbarButton *button : buttons) {
        EXPECT(prop(button, "layout") == "grouped" && button->findChild<TaskbarTitle *>()->isHidden(), "no title");
    }
    TaskbarButton *firefox = buttons.at(0);
    TaskbarButton *mystery = buttons.at(2);
    EXPECT(prop(firefox, "windows") == "many" && prop(firefox, "running") == "true" && prop(firefox, "pinned") == "true"
               && prop(firefox, "active") == "false", "several windows");
    EXPECT(prop(buttons.at(1), "windows") == "0" && prop(buttons.at(1), "running") == "false", "idle pin");
    EXPECT(prop(mystery, "windows") == "1" && prop(mystery, "pinned") == "false", "one window");
    two->setActivated(true);
    one->setMinimized(true);
    EXPECT(prop(firefox, "active") == "true" && prop(firefox, "minimized") == "false", "active if any is");
    two->setActivated(false);
    two->setMinimized(true);
    EXPECT(prop(firefox, "active") == "false" && prop(firefox, "minimized") == "true", "minimized if all are");
    one->close();
    one.reset();
    EXPECT(prop(firefox, "windows") == "1" && f.buttons() == buttons, "same buttons");
    x->setAppId("mystery2");
    EXPECT(f.buttons() == buttons && mystery->key() == "app:mystery2", "even if a lone window's app_id changes");
    two->here = false;
    f.setElsewhere(true);
    EXPECT(prop(firefox, "elsewhere") == "true" && prop(firefox, "windows") == "0" && firefox->windows().isEmpty(),
           "elsewhere");
    QTest::mouseClick(firefox, Qt::LeftButton);
    EXPECT(two->calls == QStringList{"activate"}, "click switches there");
    two->here = true;
    f.setElsewhere(false);

    const auto three = f.open("firefox", "three");
    f.configure(taskbarconfig::grouped, false);
    EXPECT(f.shown() == QStringList({"firefox:two", "firefox:three", "utilities-terminal", "app:mystery2:x"})
               && f.buttons().at(0) == firefox, "labelled again");
    EXPECT(prop(firefox, "windows") == "1" && prop(firefox, "layout") == "labelled"
               && firefox->findChild<TaskbarTitle *>()->isVisible(), "with titles");

    f.applet->onPanelEdgeChanged(Qt::RightEdge, Qt::Vertical);
    EXPECT(f.buttons().size() == 3 && prop(f.buttons().at(0), "layout") == "grouped", "always grouped when vertical");
    f.applet->onPanelEdgeChanged(Qt::TopEdge, Qt::Horizontal);
    EXPECT(f.buttons().size() == 4, "back to the setting");
    const Fixture vertical(60, Qt::LeftEdge);
    const auto w = std::make_unique<FakeWindow>("mystery");
    vertical.model->addWindow(w.get());
    EXPECT(prop(vertical.buttons().at(0), "layout") == "grouped", "vertical from the start");
}

void testSlidingPins()
{
    Fixture f;
    for (const char *id : {"firefox", "utilities-terminal", "system-file-manager"})
        f.model->pin(QString(id) + ".desktop");
    f.configure(taskbarconfig::openpins, taskbarconfig::openpins_slide);
    TaskbarButton *terminal = f.buttons().at(1);
    const auto x = f.open("x", "x");
    auto one = f.open("utilities-terminal", "1");
    const auto two = f.open("utilities-terminal", "2");
    EXPECT(f.shown() == QStringList({"firefox", "system-file-manager", "app:x:x", "utilities-terminal:1",
                                     "utilities-terminal:2"}), "an open pin moves to the end");
    EXPECT(f.buttons().at(3) == terminal && prop(terminal, "pinned") == "true", "with its button");
    const auto gaps = [&] {
        QStringList values;
        for (TaskbarButton *button : f.buttons())
            values << prop(button, "gap");
        return values;
    };
    EXPECT(gaps() == QStringList({"false", "true", "true", "true", "true"}), "no gap between idle pins");
    f.setElsewhere(true);
    EXPECT(!gaps().contains("false"), "unless they can have a border");
    f.setElsewhere(false);
    f.configure(taskbarconfig::openpins, taskbarconfig::openpins_inplace);
    EXPECT(!gaps().contains("false"), "or open in place");
    f.configure(taskbarconfig::openpins, taskbarconfig::openpins_slide);
    f.configure(taskbarconfig::grouped, true);
    EXPECT(f.buttons().size() == 4 && f.buttons().at(3)->windows().size() == 2, "grouped too");
    f.configure(taskbarconfig::grouped, false);
    one->close();
    one.reset();
    two->close();
    EXPECT(f.shown() == QStringList({"firefox", "utilities-terminal", "system-file-manager", "app:x:x"}),
           "and back to its place");
}

void testSeparatePins()
{
    Launchers launchers;
    Fixture f(1000, Qt::BottomEdge, &launchers.entries);
    f.model->pin("firefox.desktop");
    f.model->pin("utilities-terminal.desktop");
    QSettings("Forest", "Taskbar").remove(taskbarconfig::openpins);
    f.applet->reloadSettings(); // separate by default
    launchers.report("firefox", {{"count", qint64(3)}, {"count-visible", true}});
    EXPECT(extras(f) == QStringList({"3/-1/", "/-1/"}), "badge on the pin");
    const QList<TaskbarButton *> pins = f.buttons();
    const auto one = f.open("firefox", "1");
    const auto x = f.open("x", "x");
    auto two = f.open("firefox", "2");
    const QStringList original{"firefox", "utilities-terminal", "firefox:1", "app:x:x", "firefox:2"};
    EXPECT(f.shown() == original && f.buttons().mid(0, 2) == pins, "windows in the order they opened");
    EXPECT(extras(f) == QStringList({"/-1/", "/-1/", "3/-1/", "/-1/", "/-1/"}), "badge on the first window");
    QTest::mouseClick(pins.at(0), Qt::LeftButton);
    EXPECT(f.ran("firefox") && one->calls.isEmpty() && two->calls.isEmpty(), "pins always launch");
    QTest::mouseClick(f.buttons().at(4), Qt::LeftButton);
    EXPECT(two->calls == QStringList{"activate"} && one->calls.isEmpty(), "windows activate");

    const auto dragTo = [&](int from, int to) {
        TaskbarButton *button = f.buttons().at(from);
        const QPoint target = f.buttons().at(to)->geometry().center() + QPoint(from < to ? 5 : -5, 0);
        mouse(QEvent::MouseButtonPress, button, button->geometry().center(), Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseMove, button, target, Qt::NoButton, Qt::LeftButton);
        settle();
        mouse(QEvent::MouseButtonRelease, button, target, Qt::LeftButton, Qt::NoButton);
        settle();
    };
    dragTo(4, 3);
    EXPECT(f.shown().mid(2) == QStringList({"firefox:1", "firefox:2", "app:x:x"}), "windows move one by one");
    dragTo(2, 0);
    EXPECT(f.shown().mid(0, 2) == original.mid(0, 2), "but not among the pins");
    dragTo(0, 1);
    EXPECT(f.pins() == QStringList({"utilities-terminal.desktop", "firefox.desktop"}), "pins move too");

    f.configure(taskbarconfig::grouped, true);
    QList<TaskbarButton *> buttons = f.buttons();
    EXPECT(buttons.size() == 4 && buttons.at(1)->key() == "firefox.desktop" && buttons.at(1)->windows().isEmpty()
               && buttons.at(2)->key() == "firefox.desktop" && buttons.at(2)->windows().size() == 2,
           "one icon per open app after the pins");
    dragTo(3, 2);
    EXPECT(f.buttons().at(2)->key() == "app:x", "open apps move, pinned or not");

    auto *separator = f.applet->findChild<QFrame *>("panelSeparator");
    EXPECT(separator->isVisible() && f.applet->layout()->indexOf(separator) == 2, "separator after the pins");
    EXPECT(prop(f.buttons().at(0), "gap") == "false" && prop(f.buttons().at(1), "gap") == "false"
               && prop(f.buttons().at(2), "gap") == "true", "no gaps up to the separator");
    f.configure(taskbarconfig::separator, false);
    EXPECT(separator->isHidden() && f.buttons().size() == 4, "can be turned off");
    EXPECT(prop(f.buttons().at(0), "gap") == "false" && prop(f.buttons().at(1), "gap") == "true",
           "then the last pin needs one");
    f.configure(taskbarconfig::separator, true);
    f.applet->onPanelEdgeChanged(Qt::LeftEdge, Qt::Vertical);
    EXPECT(separator->isVisible(), "vertical panel");
    f.applet->onPanelEdgeChanged(Qt::BottomEdge, Qt::Horizontal);
    f.configure(taskbarconfig::openpins, taskbarconfig::openpins_slide);
    EXPECT(separator->isHidden(), "only for separate pins");
    f.configure(taskbarconfig::openpins, taskbarconfig::openpins_separate);
    x->here = false;

    for (FakeWindow *window : {one.get(), two.get()})
        window->here = false;
    f.setElsewhere(true);
    f.model->changed();
    EXPECT(f.buttons().size() == 2 && prop(f.buttons().at(1), "elsewhere") == "false", "nothing elsewhere on launchers");
    EXPECT(separator->isVisible() && f.applet->layout()->indexOf(separator) == 2, "separator stays without windows");
    f.configure(taskbarconfig::elsewhere, taskbarconfig::elsewhere_show);
    EXPECT(f.buttons().size() == 4, "unless all workspaces' windows are shown");
    for (const QString &pin : f.pins())
        f.model->unpin(pin);
    settle();
    EXPECT(separator->isHidden(), "but needs pins");
    f.model->pin("utilities-terminal.desktop");
    f.model->pin("firefox.desktop");
    f.configure(taskbarconfig::openpins, taskbarconfig::openpins_inplace);
    f.configure(taskbarconfig::grouped, false);
    EXPECT(f.shown() == QStringList({"utilities-terminal", "firefox:1", "firefox:2", "app:x:x"}), "in any mode");
}

void testGroupedClicks()
{
    Fixture f;
    f.configure(taskbarconfig::grouped, true);
    f.model->pin("firefox.desktop");
    f.model->pin("utilities-terminal.desktop");
    const auto button = [&](int i) { return f.buttons().at(i); };
    QTest::mouseClick(button(0), Qt::LeftButton);
    EXPECT(f.ran("firefox"), "launches without windows");
    auto one = f.open("firefox", "one");
    QTest::mouseClick(button(0), Qt::LeftButton);
    EXPECT(one->calls == QStringList{"activate"} && !previewPopup(), "activates a single window");
    const auto two = f.open("firefox", "two");
    one->setActivated(true);
    one->setActivated(false);
    two->setActivated(true);
    hover(button(0), true);
    EXPECT(waitFor([] { return previewPopup() != nullptr; }), "strip open");
    QTest::mouseClick(button(0), Qt::LeftButton);
    EXPECT(one->calls.size() == 2 && two->calls.isEmpty() && !previewPopup(),
           "activates the first of several, whichever was used last");
    QTest::mouseClick(button(0), Qt::MiddleButton);
    EXPECT(f.ran("firefox") && !previewPopup(), "middle click launches another");

    // The button's drags, drops and order are per app.
    mouse(QEvent::MouseButtonPress, button(0), button(0)->geometry().center(), Qt::LeftButton, Qt::LeftButton);
    TaskbarButton *dragged = button(0);
    mouse(QEvent::MouseMove, dragged, QPoint(f.applet->width(), 5), Qt::NoButton, Qt::LeftButton);
    settle();
    mouse(QEvent::MouseButtonRelease, dragged, dragged->geometry().center(), Qt::LeftButton, Qt::NoButton);
    EXPECT(f.pins() == QStringList({"utilities-terminal.desktop", "firefox.desktop"}) && button(1) == dragged
               && !previewPopup(), "reordered");

    Fixture narrow(300);
    narrow.configure(taskbarconfig::grouped, true);
    std::vector<std::unique_ptr<FakeWindow>> windows;
    for (int i = 0; i < 40; ++i)
        windows.push_back(narrow.open(QString("app%1").arg(i)));
    EXPECT(narrow.shell.width() == 300 && narrow.buttons().constLast()->geometry().right() < narrow.applet->width(),
           "never overflows");
}

void testStrip()
{
    Fixture f;
    f.configure(taskbarconfig::grouped, true);
    f.configure(taskbarconfig::previewsize, 200);
    f.model->pin("utilities-terminal.desktop");
    auto a = f.open("firefox", "a");
    auto b = f.open("firefox", "b");
    auto c = f.open("firefox", "c");
    const auto other = f.open("mystery", "other");
    a->capturable = b->capturable = c->capturable = true;
    TaskbarButton *button = f.buttons().at(1);
    TaskbarButton *otherButton = f.buttons().at(2);
    const auto frames = [&] {
        for (FakeWindow *w : {a.get(), b.get(), c.get()}) {
            if (w && w->capture)
                emit w->capture->frameReady(frame(200, 100, Qt::red));
        }
    };
    const auto hoverOpen = [&] {
        hover(button, false);
        hover(button, true);
        EXPECT(waitFor([&] { return !b->capture.isNull(); }), "captures");
        frames();
        EXPECT(previewPopup(), "open");
    };
    hover(button, true);
    EXPECT(waitFor([&] { return a->capture && b->capture && c->capture; }) && !other->capture, "captures this app only");
    emit a->capture->frameReady(frame(200, 100, Qt::red));
    emit c->capture->frameReady(frame(200, 100, Qt::red));
    EXPECT(!previewPopup(), "waits for all of them");
    emit b->capture->frameReady(frame(200, 100, Qt::red));
    EXPECT(previewTitles() == QStringList({"a", "b", "c"}) && previewView() == "strip", "in order, none selected");
    EXPECT(previewItems().at(0)->y() == previewItems().at(2)->y(), "side by side");
    TaskbarPreviewItem *second = previewItems().at(1);
    hover(second, true);
    EXPECT(prop(second, "hover") == "true", "hover property");
    hover(second, false);
    b->setActivated(true);
    QTest::mouseClick(button, Qt::LeftButton);
    EXPECT(!previewPopup() && !b->capture && a->calls == QStringList{"activate"}, "a click raises the first and closes it");
    hover(button, false);
    hover(button, true);
    QTest::mouseClick(button, Qt::LeftButton);
    QTest::qWait(550);
    EXPECT(!previewPopup() && a->calls.size() == 2, "clicked before the hover delay");

    hoverOpen();
    QTest::mouseClick(previewItems().at(2), Qt::LeftButton);
    EXPECT(c->calls == QStringList{"activate"} && !previewPopup(), "a click on a preview activates it");

    hoverOpen();
    hover(button, false);
    clickPreviewClose(1);
    EXPECT(b->calls == QStringList{"close"} && previewTitles().size() == 3, "close button asks the window");
    const QPointer<QWidget> before = previewPopup();
    const QPointer<FakeCapture> kept = a->capture;
    b->close();
    b.reset();
    EXPECT(previewTitles() == QStringList({"a", "c"}) && previewPopup() != before && kept && kept == a->capture,
           "the rest stays");
    hover(previewPopup(), false); // offscreen popups open under the pointer
    QTest::qWait(700);
    EXPECT(previewPopup(), "for a while, as the pointer may be outside now");
    b = f.open("firefox", "new");
    b->capturable = true;
    EXPECT(waitFor([] { return previewTitles() == QStringList({"a", "c", "new"}); }), "new window added");
    c->here = false;
    f.model->changed();
    EXPECT(previewTitles() == QStringList({"a", "new"}), "moved to another workspace");
    b->close();
    b.reset();
    EXPECT(previewTitles() == QStringList{"a"} && prop(button, "windows") == "1"
               && prop(previewItems().at(0), "alone") == "true", "last one");
    hover(previewPopup(), false);
    EXPECT(waitFor([] { return !previewPopup(); }), "closes without the pointer");
    hover(button, true);
    EXPECT(waitFor([&] { return !a->capture.isNull(); }), "a single window");
    emit a->capture->frameReady(frame(200, 100, Qt::red));
    clickPreviewClose(0);
    EXPECT(a->calls.last() == "close" && !previewPopup(), "closes with its only window");
    a.reset();
    c.reset();
}

void testStripSizes()
{
    Fixture f;
    f.configure(taskbarconfig::grouped, true);
    f.applet->onPanelEdgeChanged(Qt::BottomEdge, Qt::Horizontal);
    const int screenWidth = f.shell.screen()->size().width();
    std::vector<std::unique_ptr<FakeWindow>> windows;
    const auto add = [&](int count) {
        while (int(windows.size()) < count) {
            auto window = std::make_unique<FakeWindow>("firefox");
            window->setTitle(QString::number(windows.size()));
            window->capturable = true;
            f.model->addWindow(window.get());
            windows.push_back(std::move(window));
        }
        settle();
    };
    const auto frames = [&] {
        for (const auto &window : windows) {
            if (window->capture)
                emit window->capture->frameReady(frame(window->capture->maxSize.width(), 50, Qt::red));
        }
    };
    const auto capturing = [&] {
        settle();
        return std::count_if(windows.cbegin(), windows.cend(), [](const auto &w) { return !w->capture.isNull(); });
    };
    add(2);
    f.buttons().at(0)->setAttribute(Qt::WA_UnderMouse); // keeps it open
    hover(f.buttons().at(0), true);
    EXPECT(waitFor([&] { return capturing() == 2; }), "captures");
    frames();
    const int full = windows[0]->capture->maxSize.width();
    EXPECT(full == taskbarconfig::previewsize_default && previewView() == "strip", "two at full size");
    const QPointer<FakeCapture> first = windows[0]->capture;
    add(4);
    EXPECT(!first && capturing() == 4, "smaller images for more windows");
    frames();
    const int smaller = windows[0]->capture->maxSize.width();
    EXPECT(smaller < full && smaller >= 120 && previewItems().size() == 4 && previewView() == "strip", "shrunk");
    EXPECT(previewPopup()->width() <= screenWidth, "fits the screen");
    add(9);
    EXPECT(previewItems().size() == 9 && previewView() == "list" && capturing() == 0, "then a list, without captures");
    EXPECT(previewPopup()->width() <= screenWidth && !previewPopup()->findChild<QScrollArea *>(), "that fits too");
    add(80);
    QWidget *popup = previewPopup();
    EXPECT(popup->height() + f.shell.height() <= f.shell.screen()->size().height(), "even when it's long");
    EXPECT(popup->findChild<QScrollArea *>(), "scrolls");
    windows.resize(2);
    EXPECT(previewView() == "list" && previewItems().size() == 2, "stays a list while open");
    previewPopup()->close();
    hover(f.buttons().at(0), true);
    EXPECT(waitFor([&] { return capturing() == 2; }), "images again next time");
}

void testTitleList()
{
    Fixture f;
    f.configure(taskbarconfig::grouped, true);
    f.configure(taskbarconfig::showpreviews, false);
    auto a = f.open("firefox", "a");
    const auto b = f.open("firefox", "b");
    a->capturable = b->capturable = true;
    TaskbarButton *button = f.buttons().at(0);
    const auto open = [&] {
        hover(button, false);
        hover(button, true);
        EXPECT(waitFor([] { return previewPopup() != nullptr; }), "opens");
    };
    open();
    EXPECT(previewView() == "list" && previewTitles() == QStringList({"a", "b"}) && !a->capture, "list of titles");
    const QList<TaskbarPreviewItem *> rows = previewItems();
    EXPECT(rows.at(0)->x() == rows.at(1)->x() && rows.at(0)->y() < rows.at(1)->y(), "below each other");
    EXPECT(rows.at(0)->findChild<TaskbarIcon *>("taskbarPreviewIcon") && !rows.at(0)->findChild<QLabel *>("taskbarPreviewImage"),
           "with icons, no images");
    a->setTitle("renamed");
    EXPECT(previewTitles().at(0) == "renamed", "title follows");
    clickPreviewClose(0);
    EXPECT(a->calls == QStringList{"close"} && previewPopup(), "close button");
    a->close();
    a.reset();
    EXPECT(previewTitles() == QStringList{"b"}, "row removed");
    previewPopup()->close();
    hover(button, true);
    QTest::qWait(550);
    EXPECT(!previewPopup(), "not for a single window");
    const auto c = f.open("firefox", "c");
    open();
    QTest::mouseClick(previewItems().at(1), Qt::LeftButton);
    EXPECT(c->calls == QStringList{"activate"} && !previewPopup(), "click");
    open();
    f.setElsewhere(true);
    EXPECT(previewPopup(), "unrelated settings leave it alone");
    f.configure(taskbarconfig::grouped, false);
    EXPECT(!previewPopup(), "closes when the layout changes");
}

void testGroupMenu()
{
    Fixture f;
    f.configure(taskbarconfig::grouped, true);
    auto a = f.open("firefox", "a");
    const auto openMenu = [&] {
        QTest::mouseClick(f.buttons().at(0), Qt::RightButton);
        return qobject_cast<QMenu *>(QApplication::activePopupWidget());
    };
    QMenu *menu = openMenu();
    EXPECT(texts(menu) == QStringList({"New && Blank", "Private", "-", "Raise", "Maximize", "Demaximize", "Minimize",
                                       "Pin to Taskbar", "Close"}), "single window");
    auto b = f.open("firefox", "b");
    EXPECT(!menu->isVisible(), "closes when the windows change");
    const auto elsewhere = std::make_unique<FakeWindow>("firefox");
    elsewhere->here = false;
    f.model->addWindow(elsewhere.get());
    menu = openMenu();
    EXPECT(texts(menu) == QStringList({"New && Blank", "Private", "-", "Minimize all", "Pin to Taskbar", "Close all"}),
           "several windows");
    trigger(menu, "Minimize all");
    a->setActivated(true);
    b->setActivated(true);
    EXPECT(menu->isVisible(), "stays when another window is used");
    trigger(menu, "Close all");
    EXPECT(a->calls == QStringList({"minimize", "close"}) && b->calls == a->calls && elsewhere->calls.isEmpty(),
           "all of them here");
    trigger(menu, "Pin to Taskbar");
    EXPECT(f.pins() == QStringList{"firefox.desktop"}, "pinned");
    menu->close();
}

void testShrinking()
{
    Fixture f(600);
    EXPECT(f.applet->sizeHint().width() > 20, "room to drop a pin on an empty one");
    auto *clock = new QLabel("12:34 clock", f.panel);
    static_cast<QBoxLayout *>(f.panel->layout())->addWidget(clock);
    settle();
    const int clockWidth = clock->width();
    f.model->pin("firefox.desktop");
    f.model->pin("utilities-terminal.desktop");
    const int pinWidth = f.buttons().at(0)->width();
    std::vector<std::unique_ptr<FakeWindow>> windows;
    const auto fill = [&](int count) {
        while (int(windows.size()) < count)
            windows.push_back(f.open("mystery", "A fairly long window title that needs eliding"));
    };
    const auto check = [&](const char *what) {
        int least = 10000;
        int most = 0;
        for (TaskbarButton *button : f.buttons().mid(2)) {
            least = qMin(least, button->width());
            most = qMax(most, button->width());
        }
        EXPECT(most - least <= 1, what);
        EXPECT(f.shell.width() == 600 && clock->width() == clockWidth, "panel and neighbours unaffected");
        EXPECT(f.buttons().constLast()->geometry().right() < f.applet->width(), "no overflow");
        return most;
    };
    EXPECT(f.applet->sizeHint().width() == 2 * pinWidth, "as long as its buttons");
    fill(1);
    EXPECT(check("one") == taskbarconfig::maxbuttonsize_default, "maximum width");
    auto *title = f.buttons().at(2)->findChild<QLabel *>("taskbarTitle");
    EXPECT(title->text().endsWith(QChar(0x2026)), "long title elided");
    fill(5);
    const int five = check("shrunk evenly");
    EXPECT(five < taskbarconfig::maxbuttonsize_default && f.buttons().at(0)->width() == pinWidth, "only windows shrink");
    const int minimum = f.buttons().at(2)->minimumSizeHint().width();
    fill((f.applet->width() - 2 * pinWidth) / minimum);
    EXPECT(check("icon-only") >= minimum && title->text().isEmpty(), "down to icon-only");
    fill(60);
    check("beyond icon-only");
    EXPECT(f.shell.minimumSizeHint().width() < 600, "panel not forced wider");

    QSettings settings("Forest", "Taskbar");
    settings.setValue(taskbarconfig::maxbuttonsize, 90);
    settings.sync();
    windows.resize(2);
    f.applet->reloadSettings();
    EXPECT(check("configured") == 90, "configured maximum");
}

void testIcons()
{
    Fixture f;
    f.model->pin("firefox.desktop");
    const auto iconKey = [&] { return f.buttons().at(0)->findChild<TaskbarIcon *>()->icon().cacheKey(); };
    QPixmap pixmap(22, 22);
    pixmap.fill(Qt::red);
    pixmap.save(f.tmp.filePath("red.png"));
    const qint64 before = iconKey();
    writeEntry(f.tmp.filePath("applications/firefox.desktop"), "Icon=" + f.tmp.filePath("red.png").toUtf8() + '\n');
    EXPECT(waitFor([&] { return iconKey() != before; }), "icon follows the app index");
    TaskbarIcon *icon = f.buttons().at(0)->findChild<TaskbarIcon *>();
    EXPECT(colorAt(icon, icon->rect().center()) == QColor(Qt::red), "icon painted");
}

// Compares with other panel buttons. TASKBAR_SCREENSHOT_DIR
// saves what it looks like.
void testThemes()
{
    for (const QString theme : {"Round-Dark", "Round-Light", "Circle-Dark", "Circle-Light"}) {
        applyRepoTheme(theme);
        Fixture f(1100);

        Panel reference;
        const auto addReference = [&](panelbutton::Type type, const char *icon, const char *text, bool down) {
            auto *button = new panelbutton(type);
            button->setIcon(QString(icon));
            button->setText(text);
            button->setDown(down);
            if (type == panelbutton::IconAndText)
                button->setFixedWidth(taskbarconfig::maxbuttonsize_default);
            static_cast<QBoxLayout *>(reference.layout())->addWidget(button);
            return button;
        };
        panelbutton *quick = addReference(panelbutton::Icon, "firefox", "", false);
        panelbutton *quickHover = addReference(panelbutton::Icon, "system-file-manager", "", false);
        quickHover->setMouseOver(true);
        panelbutton *idle = addReference(panelbutton::IconAndText, "libreoffice-writer", "Report.odt — Writer", false);
        panelbutton *active = addReference(panelbutton::IconAndText, "utilities-terminal", "nicholas@host: ~/Projects/forest", true);
        addReference(panelbutton::IconAndText, "utilities-terminal", "Hovered", false)->setMouseOver(true);
        static_cast<QBoxLayout *>(reference.layout())->addStretch(1);
        reference.resize(1100, 40);
        reference.show();

        for (const char *id : {"firefox", "system-file-manager", "utilities-terminal"})
            f.model->pin(QString(id) + ".desktop");
        const auto writer = f.open("libreoffice-writer", "Report.odt — Writer");
        const auto shell1 = f.open("utilities-terminal", "nicholas@host: ~/Projects/forest");
        const auto shell2 = f.open("utilities-terminal", "Hovered");
        const auto minimized = f.open("mystery", "Minimized");
        const auto urgent = f.open("mystery", "Urgent");
        const auto elsewhere = f.open("firefox", "Elsewhere");
        elsewhere->here = false;
        shell1->setActivated(true);
        minimized->setMinimized(true);
        f.setElsewhere(true);
        const QList<TaskbarButton *> buttons = f.buttons();
        EXPECT(buttons.size() == 7, "buttons");
        hover(buttons.at(1), true);
        hover(buttons.at(3), true);
        TaskbarButtonState state; // nothing feeds it yet
        state.running = state.urgent = true;
        state.windows = 1;
        buttons.at(6)->setState(state);
        settle();

        const int gap = 3; // after every labelled button, open or not
        EXPECT(buttons.at(0)->size() == quick->size() + QSize(gap, 0), qPrintable(theme + ": pin sized like quicklaunch"));
        EXPECT(buttons.at(0)->contentsMargins().right() == buttons.at(2)->contentsMargins().right(),
               qPrintable(theme + ": same gap after pins and windows"));
        EXPECT(buttons.at(4)->height() == idle->height(), qPrintable(theme + ": window button as tall as other panel buttons"));
        EXPECT(buttons.at(2)->size() == active->size(), qPrintable(theme + ": active button sized like other panel buttons"));
        // The border and some of the fill, left of the icon.
        const auto edge = [](QWidget *panel, QWidget *button) {
            const QRect strip(button->mapTo(panel, QPoint(0, 0)), QSize(4, button->height()));
            return panel->grab(strip).toImage().convertToFormat(QImage::Format_RGB32);
        };
        EXPECT(edge(f.panel, buttons.at(1)) == edge(&reference, quickHover),
               qPrintable(theme + ": hover looks like other panel buttons"));
        QTest::mousePress(buttons.at(1), Qt::LeftButton);
        quickHover->setDown(true);
        EXPECT(edge(f.panel, buttons.at(1)) == edge(&reference, quickHover),
               qPrintable(theme + ": pressed looks like other panel buttons"));
        QTest::mouseRelease(buttons.at(1), Qt::LeftButton, {}, QPoint(-5, -5));
        quickHover->setDown(false);
        const auto border = [&](int index) {
            auto *face = buttons.at(index)->findChild<QWidget *>("taskbarFace");
            return colorAt(f.panel, face->mapTo(f.panel, QPoint(face->width() / 2, 0)));
        };
        const QColor background = f.panel->palette().color(QPalette::Window);
        EXPECT(border(4) == background, qPrintable(theme + ": no border on labelled windows"));
        EXPECT(edge(f.panel, buttons.at(2)) == edge(&reference, active),
               qPrintable(theme + ": focused looks like a pressed panel button"));
        const auto shoot = [&](const QString &what, QWidget *widget) {
            if (!screenshotDir().isEmpty())
                widget->grab().save(screenshotDir() + '/' + theme + '-' + what + ".png");
        };
        shoot("reference", &reference);
        f.configure(taskbarconfig::openpins, taskbarconfig::openpins_separate);
        shoot("separate-labelled", f.panel);
        f.configure(taskbarconfig::openpins, taskbarconfig::openpins_inplace);
        hover(f.buttons().at(1), true);
        shoot("states", f.panel);
        if (!screenshotDir().isEmpty()) {
            QImage picture(QSize(250, 150), QImage::Format_RGB32);
            QPainter painter(&picture);
            QLinearGradient gradient(0, 0, 250, 150);
            gradient.setColorAt(0, "#204060");
            gradient.setColorAt(1, "#80a0c0");
            painter.fillRect(picture.rect(), gradient);
            painter.end();
            shell1->capturable = true;
            for (const auto &[name, button] : {std::pair("preview", 2), {"preview-icon", 4}}) {
                hover(buttons.at(button), true);
                if (button == 2 && waitFor([&] { return !shell1->capture.isNull(); }))
                    emit shell1->capture->frameReady(picture);
                waitFor([] { return previewPopup() != nullptr; });
                shoot(name, previewPopup());
                hover(buttons.at(button), false);
            }
            auto *close = previewPopup()->findChild<QPushButton *>();
            hover(close, true);
            QMouseEvent move(QEvent::MouseMove, QPointF(9, 9), close->mapToGlobal(QPointF(9, 9)), Qt::NoButton,
                             Qt::NoButton, Qt::NoModifier); // QPushButton wants one too
            QApplication::sendEvent(close, &move);
            shoot("preview-close-hover", previewPopup());
            previewPopup()->close();
        }
        f.applet->onPanelEdgeChanged(Qt::TopEdge, Qt::Horizontal);
        settle();
        shoot("top-edge", f.panel);
        if (!screenshotDir().isEmpty()) {
            f.applet->onPanelEdgeChanged(Qt::LeftEdge, Qt::Vertical);
            f.applet->setParent(nullptr);
            f.applet->resize(48, 330);
            f.applet->show();
            settle();
            shoot("vertical", f.applet);
            static_cast<QBoxLayout *>(f.panel->layout())->addWidget(f.applet, 5);
            settle();
        }
        f.applet->onPanelEdgeChanged(Qt::BottomEdge, Qt::Horizontal);
        f.shell.resize(480, 40);
        settle();
        shoot("shrunk", f.panel);
        f.shell.resize(330, 40);
        settle();
        shoot("full", f.panel);
    }
    qApp->setStyleSheet({});
}

void testGroupedThemes()
{
    for (const QString theme : {"Round-Dark", "Round-Light", "Circle-Dark", "Circle-Light"}) {
        applyRepoTheme(theme);
        Fixture f(500);
        f.configure(taskbarconfig::grouped, true);
        const auto shoot = [&](const QString &what, QWidget *widget) {
            if (widget && !screenshotDir().isEmpty())
                widget->grab().save(screenshotDir() + '/' + theme + '-' + what + ".png");
        };
        for (const char *id : {"system-file-manager", "firefox", "utilities-terminal", "libreoffice-writer"})
            f.model->pin(QString(id) + ".desktop");
        std::vector<std::unique_ptr<FakeWindow>> shells;
        for (const char *title : {"nicholas@host: ~/Projects/forest — a rather long title", "htop", "vim notes.md"}) {
            shells.push_back(f.open("utilities-terminal", title));
            shells.back()->capturable = true;
        }
        const auto writer = f.open("libreoffice-writer", "Report.odt — Writer");
        const auto minimized = f.open("mystery", "Minimized");
        const auto elsewhere = f.open("firefox", "Elsewhere");
        elsewhere->here = false;
        f.setElsewhere(true);
        minimized->setMinimized(true);
        TaskbarButton *button = f.buttons().at(2);
        const auto cards = [](TaskbarButton *b) {
            QList<QWidget *> visible;
            for (QWidget *card : b->findChildren<QWidget *>("taskbarStack")) {
                if (card->isVisible())
                    visible.append(card);
            }
            return visible;
        };
        const auto checkSizes = [&](const char *what) {
            for (TaskbarButton *b : f.buttons()) {
                auto *face = b->findChild<QWidget *>("taskbarFace");
                EXPECT(face->width() == face->height(), qPrintable(theme + what + ": square"));
                const int behind = qBound(0, int(b->windows().size()) - 1, 2);
                EXPECT(cards(b).size() == behind, qPrintable(theme + what + ": a card per window, up to three"));
                QRect all = face->geometry();
                for (QWidget *card : cards(b)) {
                    EXPECT(card->size() == face->size(), qPrintable(theme + what + ": cards the same size"));
                    all |= card->geometry();
                }
                EXPECT(all == b->contentsRect(), qPrintable(theme + what + ": cards fill the button"));
            }
        };
        checkSizes(" bottom");
        const auto writer2 = f.open("libreoffice-writer", "Letter.odt — Writer");
        checkSizes(" two windows");
        const auto rightEdge = [](TaskbarButton *b, QWidget *card) {
            return colorAt(b, QPoint(card->geometry().right(), b->height() / 2));
        };
        const auto border = [&](int index) {
            auto *face = f.buttons().at(index)->findChild<QWidget *>("taskbarFace");
            return colorAt(f.panel, face->mapTo(f.panel, QPoint(face->width() / 2, 0)));
        };
        EXPECT(border(4) != border(0), qPrintable(theme + ": a border shows an app is open"));
        const QColor plain = rightEdge(f.buttons().at(0), f.buttons().at(0)->findChild<QWidget *>("taskbarFace"));
        for (QWidget *card : cards(button))
            EXPECT(rightEdge(button, card) != plain, qPrintable(theme + ": cards behind show"));
        shoot("grouped-idle", f.panel);
        shells[0]->setActivated(true);
        hover(f.buttons().at(3), true);
        hover(f.buttons().at(3), false);
        settle();
        shoot("grouped", f.panel);
        hover(f.buttons().at(3), true);
        shoot("grouped-hover", f.panel);
        hover(f.buttons().at(3), false);

        hover(button, true);
        EXPECT(waitFor([&] { return !shells[2]->capture.isNull(); }), "captures");
        const auto frames = [&] {
            const char *colors[] = {"#204060", "#602040", "#406020"};
            for (int i = 0; i < 3; ++i) {
                if (!shells[i]->capture)
                    continue;
                const QSize max = shells[i]->capture->maxSize;
                QImage picture(i == 1 ? QSize(max.width() * 2 / 3, max.height()) : max, QImage::Format_RGB32);
                QPainter painter(&picture);
                QLinearGradient gradient(QPointF(), picture.rect().bottomRight());
                gradient.setColorAt(0, colors[i]);
                gradient.setColorAt(1, "#90a0b0");
                painter.fillRect(picture.rect(), gradient);
                if (i == 1) // its shadow has to set it apart
                    painter.fillRect(picture.rect(), f.panel->palette().color(QPalette::Window));
                painter.end();
                emit shells[i]->capture->frameReady(picture);
            }
        };
        frames();
        EXPECT(previewItems().size() == 3 && previewPopup()->width() <= f.shell.screen()->size().width(),
               qPrintable(theme + ": strip fits"));
        // Its border, and the fill next to that.
        const auto itemColors = [](int index) {
            QWidget *item = previewItems().at(index);
            const QImage image = previewPopup()->grab().toImage();
            const QPoint left = item->mapTo(previewPopup(), QPoint(0, item->height() / 2));
            return std::pair(image.pixelColor(left), image.pixelColor(left + QPoint(2, 0)));
        };
        const auto normal = itemColors(1);
        hover(previewItems().at(1), true);
        // The end of the image's shadow tints them very slightly.
        const auto close = [](const QColor &a, const QColor &b) {
            return qAbs(a.red() - b.red()) <= 4 && qAbs(a.green() - b.green()) <= 4 && qAbs(a.blue() - b.blue()) <= 4;
        };
        const auto hovered = itemColors(1);
        EXPECT(close(hovered.first, f.panel->palette().color(QPalette::Highlight))
                   && close(hovered.second, normal.second),
               qPrintable(theme + ": only outlined on hover"));
        shoot("strip-hover", previewPopup());
        previewPopup()->close();
        hover(f.buttons().at(4), true);
        EXPECT(waitFor([] { return previewPopup() != nullptr; }) && previewItems().size() == 1, "one window");
        const auto alone = itemColors(0);
        hover(previewItems().at(0), true);
        EXPECT(itemColors(0) == alone, qPrintable(theme + ": a lone window has no hover look"));
        hover(f.buttons().at(4), false);
        previewPopup()->close();
        f.configure(taskbarconfig::showpreviews, false);
        hover(button, true);
        EXPECT(waitFor([] { return previewView() == "list"; }), "list");
        hover(previewItems().at(2), true);
        shoot("list", previewPopup());
        previewPopup()->close();
        std::vector<std::unique_ptr<FakeWindow>> more;
        for (int i = 0; i < 30; ++i)
            more.push_back(f.open("utilities-terminal", QString("Window %1").arg(i)));
        hover(button, true);
        EXPECT(waitFor([] { return previewPopup() != nullptr; }), "long list");
        shoot("list-long", previewPopup());
        previewPopup()->close();
        more.clear();

        f.applet->onPanelEdgeChanged(Qt::TopEdge, Qt::Horizontal);
        settle();
        checkSizes(" top");
        f.configure(taskbarconfig::openpins, taskbarconfig::openpins_separate);
        shoot("separate", f.panel);
        shoot("grouped-top", f.panel);
        f.applet->onPanelEdgeChanged(Qt::LeftEdge, Qt::Vertical);
        f.applet->setParent(nullptr);
        f.applet->resize(48, 400);
        f.applet->show();
        settle();
        checkSizes(" vertical");
        shoot("grouped-vertical", f.applet);
    }
    qApp->setStyleSheet({});
}

void testLauncherState()
{
    Launchers launchers;
    Fixture f(1000, Qt::BottomEdge, &launchers.entries);
    f.model->pin("firefox.desktop");
    const int pinWidth = f.buttons().at(0)->width();
    launchers.report("firefox", {{"count", qint64(3)}, {"count-visible", true}});
    TaskbarButton *pin = f.buttons().at(0);
    EXPECT(badge(pin) == "3" && pin->width() == pinWidth, "badge on an idle pin, same size");
    for (const auto &[count, text] : {std::pair(1, "1"), {99, "99"}, {100, "99+"}, {5000, "99+"}, {0, ""}}) {
        launchers.report("firefox", {{"count", qint64(count)}});
        EXPECT(badge(pin) == text, text);
    }
    launchers.report("firefox", {{"count", qint64(100)}, {"progress", 0.25}, {"progress-visible", true},
                                 {"urgent", true}});
    EXPECT(extras(f) == QStringList{"99+/25/!"} && pin->width() == pinWidth, "all on the pin");

    auto one = f.open("firefox", "one");
    const auto two = f.open("firefox", "two");
    const auto x = f.open("mystery", "x");
    EXPECT(extras(f) == QStringList({"99+/25/!", "/-1/", "/-1/"}), "only on the app's first button");
    launchers.report("mystery", {{"count", qint64(4)}, {"count-visible", true}});
    EXPECT(extras(f) == QStringList({"99+/25/!", "/-1/", "4/-1/"}), "unmatched windows too");
    one->close();
    one.reset();
    EXPECT(extras(f) == QStringList({"99+/25/!", "4/-1/"}) && f.shown().at(0) == "firefox:two",
           "moves to the next window");
    two->close();
    EXPECT(extras(f) == QStringList({"99+/25/!", "4/-1/"}), "and back to the pin");
}

void testLauncherPlacement()
{
    applyRepoTheme("Round-Dark"); // places the bar
    Launchers launchers;
    Fixture f(1000, Qt::BottomEdge, &launchers.entries);
    launchers.report("firefox", {{"count", qint64(7)}, {"count-visible", true}, {"urgent", true}});
    auto one = f.open("firefox", "one");
    const auto two = f.open("firefox", "two");
    EXPECT(extras(f) == QStringList({"7/-1/!", "/-1/"}), "state from before the windows");
    one->close();
    one.reset();
    EXPECT(extras(f) == QStringList({"7/-1/!"}), "moves to the next window");
    one = f.open("firefox", "three");
    f.configure(taskbarconfig::grouped, true);
    EXPECT(extras(f) == QStringList({"7/-1/!"}), "on the app's button when grouped");
    f.configure(taskbarconfig::grouped, false);

    f.model->pin("firefox.desktop");
    two->here = false;
    one->here = false;
    f.model->changed();
    EXPECT(extras(f) == QStringList({"7/-1/!"}), "on a pin wherever its windows are");
    launchers.report("firefox", {{"urgent", false}, {"progress", 1.0}, {"progress-visible", true}});
    EXPECT(extras(f) == QStringList({"7/100/"}), "urgent only as long as the app says");

    TaskbarButton *button = f.buttons().at(0);
    auto *bar = button->findChild<QProgressBar *>("taskbarProgress");
    EXPECT(bar->orientation() == Qt::Horizontal && bar->width() > button->width() / 2, "along the bottom");
    f.applet->onPanelEdgeChanged(Qt::LeftEdge, Qt::Vertical);
    f.shell.resize(48, 300);
    settle();
    EXPECT(bar->orientation() == Qt::Vertical && bar->height() > bar->width(), "along the side");

    PrivateBus::disconnect("app");
    launchers.app = QDBusConnection("gone");
    EXPECT(waitFor([&] { return extras(f) == QStringList{"/-1/"}; }), "gone with the app");
    qApp->setStyleSheet({});
}

void testBadgeThemes()
{
    for (const QString theme : {"Round-Dark", "Round-Light", "Circle-Dark", "Circle-Light"}) {
        applyRepoTheme(theme);
        Launchers launchers;
        Fixture f(800, Qt::BottomEdge, &launchers.entries);
        for (const char *id : {"firefox", "system-file-manager", "utilities-terminal"})
            f.model->pin(QString(id) + ".desktop");
        const auto writer = f.open("libreoffice-writer", "Report.odt — Writer");
        const auto files = f.open("system-file-manager", "Downloads");
        const auto files2 = f.open("system-file-manager", "Music");
        const auto mystery = f.open("mystery", "Urgent");
        files->setActivated(true);
        const QList<int> widths = [&] {
            QList<int> w;
            for (TaskbarButton *button : f.buttons())
                w << button->width();
            return w;
        }();
        launchers.report("firefox", {{"count", qint64(3)}, {"count-visible", true}});
        launchers.report("libreoffice-writer", {{"count", qint64(128)}, {"count-visible", true}});
        launchers.report("system-file-manager", {{"progress", 0.6}, {"progress-visible", true}});
        launchers.report("utilities-terminal", {{"progress", 0.35}, {"progress-visible", true},
                                                {"count", qint64(12)}, {"count-visible", true}});
        launchers.report("mystery", {{"urgent", true}, {"count", qint64(1)}, {"count-visible", true}});
        const auto check = [&](const char *what) {
            for (TaskbarButton *button : f.buttons()) {
                auto *badge = button->findChild<QWidget *>("taskbarBadge");
                auto *icon = button->findChild<QWidget *>("taskbarIcon");
                if (badge->isHidden())
                    continue;
                const QRect over = badge->geometry() & icon->geometry();
                EXPECT(button->rect().contains(badge->geometry()), qPrintable(theme + what + ": badge inside"));
                EXPECT(over.height() <= icon->height() / 2, qPrintable(theme + what + ": icon still visible"));
            }
        };
        const auto shoot = [&](const QString &what) {
            if (!screenshotDir().isEmpty())
                f.panel->grab().save(screenshotDir() + '/' + theme + "-badges-" + what + ".png");
        };
        QList<int> after;
        for (TaskbarButton *button : f.buttons())
            after << button->width();
        EXPECT(after == widths, qPrintable(theme + ": no size change"));
        check(" labelled");
        shoot("labelled");
        f.applet->onPanelEdgeChanged(Qt::TopEdge, Qt::Horizontal);
        settle();
        shoot("top");
        f.applet->onPanelEdgeChanged(Qt::BottomEdge, Qt::Horizontal);
        f.shell.resize(230, 40);
        settle();
        check(" shrunk");
        shoot("shrunk");
        f.shell.resize(800, 40);
        f.configure(taskbarconfig::grouped, true);
        check(" grouped");
        shoot("grouped");
        if (!screenshotDir().isEmpty()) {
            f.applet->onPanelEdgeChanged(Qt::LeftEdge, Qt::Vertical);
            f.applet->setParent(nullptr);
            f.applet->resize(48, 260);
            f.applet->show();
            settle();
            f.applet->grab().save(screenshotDir() + '/' + theme + "-badges-vertical.png");
            static_cast<QBoxLayout *>(f.panel->layout())->addWidget(f.applet, 5);
        }
    }
    qApp->setStyleSheet({});
}

// The factory's model has to follow the host's app index.
void testFactory()
{
    QString error;
    QJsonObject info;
    auto *factory = pluginloader::load<PanelAppletFactory>(QStringLiteral(TEST_TASKBAR_APPLET_PATH),
                                                           QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID), &error, &info);
    EXPECT(factory, qPrintable("applet loads: " + error));
    if (!factory)
        return;
    EXPECT(info.value("shrink").toBool() && info.value("settings").toBool() && !info.contains("multiple"), "metadata");

    const QDBusConnection observer = QDBusConnection::sessionBus(); // private, see main()
    const auto owned = [&] { return observer.interface()->isServiceRegistered("com.canonical.Unity").value(); };

    const auto models = [&] {
        const QObjectList children = dynamic_cast<QObject *>(factory)->children();
        return std::count_if(children.cbegin(), children.cend(), [](QObject *o) { return o->inherits("TaskbarModel"); });
    };
    for (int host = 0; host < 2; ++host) {
        auto index = std::make_unique<AppIndex>(QStringList{});
        PanelAppletContext context;
        context.appIndex = index.get();
        for (int reload = 0; reload < 2; ++reload) {
            const std::unique_ptr<PanelApplet> first(factory->create(context));
            const std::unique_ptr<PanelApplet> second(factory->create(context));
            EXPECT(first && second && models() == 1, "one model shared");
            EXPECT(waitFor(owned), "name owned while there's a taskbar");
        }
        EXPECT(waitFor([&] { return !owned(); }), "and released after");
        index.reset();
        EXPECT(models() == 0, "model gone with the app index");
    }
}

void testScale()
{
    Fixture f(1200);
    auto w = f.open("firefox", "Firefox Browser");
    settle();
    EXPECT(f.buttons().size() == 1, "one labelled window");
    const int baseBtnW = f.buttons().first()->sizeHint().width();
    const int baseMinW = f.applet->minimumSizeHint().width();
    EXPECT(baseBtnW == taskbarconfig::maxbuttonsize_default && baseMinW == 40, "baseline maxbuttonsize and minimumLength");

    f.applet->onPanelScaleChanged(1.5);
    settle();
    EXPECT(f.buttons().first()->sizeHint().width() == qRound(taskbarconfig::maxbuttonsize_default * 1.5),
           "labelled button maxbuttonsize scales to 150%");
    EXPECT(f.applet->minimumSizeHint().width() == 60, "minimumLength scales to 150%");

    f.applet->onPanelScaleChanged(1.0);
    settle();
    EXPECT(f.buttons().first()->sizeHint().width() == baseBtnW && f.applet->minimumSizeHint().width() == baseMinW,
           "restores baseline sizes at 100%");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", home.filePath("data").toUtf8());
    if (screenshotDir().isEmpty())
        qputenv("XDG_DATA_DIRS", home.filePath("none").toUtf8());
    QApplication app(argc, argv);
    const PrivateBus session; // for the factory, which uses the session bus
    qputenv("DBUS_SESSION_BUS_ADDRESS", session.address.toUtf8());

    testLayout();
    testState();
    testClicks();
    testMenu();
    testPanelMenu();
    testDrops();
    testDragHover();
    testRecentMenu();
    testReordering();
    testPreview();
    testGroupedLayout();
    testSlidingPins();
    testSeparatePins();
    testGroupedClicks();
    testStrip();
    testStripSizes();
    testTitleList();
    testGroupMenu();
    testShrinking();
    testIcons();
    testLauncherState();
    testLauncherPlacement();
    testThemes();
    testGroupedThemes();
    testBadgeThemes();
    testFactory();
    testScale();
    return foresttest::finish("taskbar_applet_test");
}
