// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbar_fakes.h"
#include "test.h"

#include "library/fstyleloader/fstyleloader.h"
#include "library/pluginutills/pluginloader.h"

#include "appindex.h"
#include "panelbutton.h"
#include "taskbarapplet.h"
#include "taskbarbutton.h"
#include "taskbarconfig.h"
#include "taskbarmodel.h"

#include <QApplication>
#include <QBoxLayout>
#include <QEnterEvent>
#include <QMenu>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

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

    explicit Fixture(int width = 1000, Qt::Edge edge = Qt::BottomEdge)
    {
        QSettings settings("Forest", "Taskbar");
        settings.clear();
        settings.sync();
        for (const char *id : {"firefox", "libreoffice-writer", "system-file-manager", "utilities-terminal"}) {
            writeEntry(tmp.filePath(QString("apps/%1.desktop").arg(id)), QByteArray("Icon=") + id + '\n',
                       "touch " + tmp.filePath(QString("ran-") + id).toUtf8());
        }
        index = std::make_unique<AppIndex>(QStringList{tmp.filePath("apps")});
        model = std::make_unique<TaskbarModel>(index.get());

        auto *layout = new QVBoxLayout(&shell);
        layout->setContentsMargins(0, 0, 0, 0);
        panel = new Panel;
        layout->addWidget(panel);
        PanelAppletContext context;
        context.appIndex = index.get();
        context.panelEdge = edge;
        context.orientation = edge == Qt::LeftEdge || edge == Qt::RightEdge ? Qt::Vertical : Qt::Horizontal;
        applet = new TaskbarApplet(model.get(), [](TaskbarWindow *w) { return static_cast<FakeWindow *>(w)->here; },
                                   context);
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
        QSettings settings("Forest", "Taskbar");
        settings.setValue(taskbarconfig::showelsewhere, show);
        settings.sync();
        applet->reloadSettings();
        settle();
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
    qApp->setStyleSheet("#taskbarButton { background: #101010; qproperty-indicatorSide: BottomEdge; }"
                        "#taskbarButton[active=\"true\"] { background: #202020; padding-left: 10px; }"
                        "#taskbarButton[minimized=\"true\"] { background: #303030; }"
                        "#taskbarButton[edge=\"top\"] { qproperty-indicatorSide: TopEdge; }"
                        "#taskbarButton[windows=\"0\"] { qproperty-iconSize: 30px 20px;"
                        "                                qproperty-badgeCorner: BottomLeftCorner; }"
                        "#taskbarIndicator { min-height: 4px; max-height: 4px; background: #404040; }"
                        "#taskbarButton[active=\"true\"] #taskbarIndicator { background: #505050; }"
                        "#taskbarButton[hover=\"true\"] #taskbarIndicator { background: #606060; }"
                        "#taskbarButton[pressed=\"true\"] #taskbarIndicator { background: #707070; }");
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

    auto *indicator = button->findChild<QWidget *>("taskbarIndicator");
    const auto indicatorColor = [&] {
        settle();
        return colorAt(button, indicator->geometry().center());
    };
    const auto background = [&] {
        settle();
        return colorAt(button, button->rect().topRight() - QPoint(2, -button->height() / 4));
    };
    EXPECT(indicatorColor() == QColor("#404040") && background() == QColor("#101010"), "initial rules");
    const auto window = f.open("firefox");
    EXPECT(prop(button, "running") == "true" && prop(button, "windows") == "1", "running");
    auto *icon = button->findChild<QWidget *>("taskbarIcon");
    const int iconX = icon->x();
    window->setActivated(true);
    EXPECT(prop(button, "active") == "true" && background() == QColor("#202020"), "active rule");
    EXPECT(indicatorColor() == QColor("#505050"), "child follows the button's state");
    EXPECT(icon->x() == iconX + 10, "box model follows the state");
    hover(button, true);
    EXPECT(prop(button, "hover") == "true" && indicatorColor() == QColor("#606060"), "hover");
    QTest::mousePress(button, Qt::LeftButton);
    EXPECT(prop(button, "pressed") == "true" && indicatorColor() == QColor("#707070"), "pressed");
    QTest::mouseRelease(button, Qt::LeftButton, {}, QPoint(-5, -5));
    EXPECT(prop(button, "pressed") == "false" && window->calls.isEmpty(), "released outside: no click");
    hover(button, false);
    EXPECT(indicatorColor() == QColor("#505050"), "hover ends");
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

    EXPECT(indicator->geometry().bottom() == button->contentsRect().bottom()
               && indicator->width() == button->contentsRect().width(), "indicator along the bottom");
    f.applet->onPanelEdgeChanged(Qt::TopEdge, Qt::Horizontal);
    settle();
    EXPECT(counter.count == 1 && prop(button, "edge") == "top"
               && indicator->geometry().top() == button->contentsRect().top(), "indicator follows the edge");
    f.applet->onPanelEdgeChanged(Qt::LeftEdge, Qt::Vertical);
    settle();
    EXPECT(indicator->height() == 4 && indicator->geometry().top() > 0, "indicator centred on its side");
    EXPECT(prop(button, "edge") == "left" && button->findChild<QWidget *>("taskbarTitle")->isHidden(),
           "no titles on a vertical panel");
    EXPECT(button->findChild<QWidget *>("taskbarBadge")->isHidden()
               && button->findChild<QWidget *>("taskbarProgress")->isHidden(), "badge and progress unused");
    qApp->setStyleSheet({});
}

void testClicks()
{
    Fixture f;
    const auto ran = [&](const char *id) {
        const QString path = f.tmp.filePath(QString("ran-") + id);
        const bool done = waitFor([&] { return QFile::exists(path); });
        QFile::remove(path);
        return done;
    };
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

void testMenu()
{
    Fixture f;
    f.model->pin("firefox.desktop");
    auto window = f.open("firefox");
    const auto openMenu = [&] {
        QTest::mouseClick(f.buttons().at(0), Qt::RightButton);
        return qobject_cast<QMenu *>(QApplication::activePopupWidget());
    };
    QStringList texts;
    for (int i = 0; i < 5; ++i) {
        QMenu *menu = openMenu();
        EXPECT(menu && menu->actions().size() == 5, "window menu");
        if (!menu)
            return;
        texts << menu->actions().at(i)->text();
        menu->actions().at(i)->trigger();
        menu->close();
    }
    EXPECT(texts == QStringList({"Raise", "Maximize", "Demaximize", "Minimize", "Close"}), "windowlist's actions");
    EXPECT(window->calls == QStringList({"activate", "maximize", "demaximize", "minimize", "close"}), "actions routed");
    EXPECT(f.panel->rightClicks == 0, "panel menu not opened too");

    QMenu *menu = openMenu();
    window->close();
    window.reset();
    settle();
    EXPECT(menu && !menu->isVisible(), "menu closes with its window");
}

void testShrinking()
{
    Fixture f(600);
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
    writeEntry(f.tmp.filePath("apps/firefox.desktop"), "Icon=" + f.tmp.filePath("red.png").toUtf8() + '\n');
    EXPECT(waitFor([&] { return iconKey() != before; }), "icon follows the app index");
    TaskbarIcon *icon = f.buttons().at(0)->findChild<TaskbarIcon *>();
    EXPECT(colorAt(icon, icon->rect().center()) == QColor(Qt::red), "icon painted");
}

// Compares with quicklaunch's and windowlist's buttons. TASKBAR_SCREENSHOT_DIR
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
        addReference(panelbutton::Icon, "system-file-manager", "", false)->setMouseOver(true);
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

        EXPECT(buttons.at(0)->size() == quick->size(), qPrintable(theme + ": pin sized like quicklaunch"));
        EXPECT(buttons.at(4)->height() == idle->height(), qPrintable(theme + ": window button as tall as windowlist's"));
        EXPECT(buttons.at(2)->size() == active->size(), qPrintable(theme + ": active button sized like windowlist's"));
        const QPoint corner(taskbarconfig::maxbuttonsize_default - 25, 6);
        EXPECT(colorAt(&reference, active->mapTo(&reference, corner))
                   == colorAt(f.panel, buttons.at(2)->mapTo(f.panel, corner)), qPrintable(theme + ": active background matches"));

        const auto shoot = [&](const QString &what, QWidget *widget) {
            if (!screenshotDir().isEmpty())
                widget->grab().save(screenshotDir() + '/' + theme + '-' + what + ".png");
        };
        shoot("reference", &reference);
        shoot("states", f.panel);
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
    EXPECT(info.value("stretch").toBool() && !info.contains("settings"), "metadata");

    const auto models = [&] { return dynamic_cast<QObject *>(factory)->children().size(); };
    for (int host = 0; host < 2; ++host) {
        auto index = std::make_unique<AppIndex>(QStringList{});
        PanelAppletContext context;
        context.appIndex = index.get();
        for (int reload = 0; reload < 2; ++reload) {
            const std::unique_ptr<PanelApplet> first(factory->create(context));
            const std::unique_ptr<PanelApplet> second(factory->create(context));
            EXPECT(first && second && models() == 1, "one model shared");
        }
        index.reset();
        EXPECT(models() == 0, "model gone with the app index");
    }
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

    testLayout();
    testState();
    testClicks();
    testMenu();
    testShrinking();
    testIcons();
    testThemes();
    testFactory();
    return foresttest::finish("taskbar_applet_test");
}
