// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "library/fstyleloader/fstyleloader.h"
#include "panel/panel-plugins/taskbar/taskbarconfig.h"
#include "panelpages.h"
#include "settingsmanager.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QSpinBox>
#include <QTemporaryDir>

namespace {

void processFor(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 10);
}

void applyRepoTheme(const QString &theme)
{
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    const QStringList chain = foresttheme::chain(dir, theme);
    QApplication::setStyle(new ForestOutlineStyle);
    QApplication::setPalette(foresttheme::palette(dir, chain, QApplication::style()->standardPalette()));
    qApp->setStyleSheet(foresttheme::stylesheet(dir, chain, {"settings", "shared"}));
    QIcon::setThemeName("Papirus-Dark");
}

// TASKBAR_SCREENSHOT_DIR saves what it looks like.
void testPage()
{
    const QStringList pins{"a.desktop", "/own/b.desktop"};
    {
        QSettings settings("Forest", "Taskbar");
        taskbarconfig::writePins(settings, pins);
        settings.setValue(taskbarconfig::previewsize, 300);
    }
    {
        QSettings settings("Forest", "Panel");
        panelconfig::writeApplets(settings, "panel-1", {{"taskbar", "taskbar-1"}});
    }
    SettingsManager window;
    window.load_settings_ui();
    window.open_path(panelpages::appletPath("panel-1", "taskbar-1"));
    window.resize(900, 500);
    window.show();
    processFor(50);

    const QList<QComboBox *> combos = window.findChildren<QComboBox *>();
    const QList<QCheckBox *> checks = window.findChildren<QCheckBox *>();
    const QList<QSpinBox *> spins = window.findChildren<QSpinBox *>();
    EXPECT(combos.size() == 3 && checks.size() == 2 && spins.size() == 2, "controls");
    if (combos.size() != 3 || checks.size() != 2 || spins.size() != 2)
        return;
    QComboBox *layout = combos.at(0);
    QComboBox *elsewhere = combos.at(1);
    QComboBox *openPins = combos.at(2);
    QCheckBox *separator = checks.at(0);
    QCheckBox *previews = checks.at(1);
    const auto pinsOffered = [&] { return bool(elsewhere->model()->flags(elsewhere->model()->index(1, 0)) & Qt::ItemIsEnabled); };
    QSpinBox *buttonWidth = spins.at(0);
    QSpinBox *previewSize = spins.at(1);
    EXPECT(layout->currentIndex() == 0 && buttonWidth->isEnabled(), "labelled by default");
    EXPECT(elsewhere->currentIndex() == 0 && previews->isChecked()
               && buttonWidth->value() == taskbarconfig::maxbuttonsize_default && previewSize->value() == 300, "loaded");
    const QString dir = qEnvironmentVariable("TASKBAR_SCREENSHOT_DIR");
    if (!dir.isEmpty())
        window.grab().save(dir + "/settings.png");

    EXPECT(openPins->currentIndex() == 0 && !pinsOffered() && separator->isEnabled() && separator->isChecked(),
           "separate pins and separator by default");
    separator->setChecked(false);
    openPins->setCurrentIndex(1);
    openPins->setCurrentIndex(2);
    EXPECT(pinsOffered() && !separator->isEnabled(), "sliding pins do");
    elsewhere->setCurrentIndex(2);
    buttonWidth->setValue(200);
    layout->setCurrentIndex(1);
    EXPECT(!buttonWidth->isEnabled(), "no button width when grouped");
    if (!dir.isEmpty())
        window.grab().save(dir + "/settings-grouped.png");
    previews->setChecked(false);
    EXPECT(!previewSize->isEnabled(), "size follows the previews");
    processFor(700);
    QSettings settings("Forest", "Taskbar");
    EXPECT(settings.value(taskbarconfig::elsewhere).toString() == taskbarconfig::elsewhere_show
               && !settings.value(taskbarconfig::separator, true).toBool() && settings.value(taskbarconfig::grouped).toBool()
               && settings.value(taskbarconfig::maxbuttonsize).toInt() == 200
               && !settings.value(taskbarconfig::showpreviews, true).toBool(), "saved");
    EXPECT(settings.value(taskbarconfig::openpins).toString() == taskbarconfig::openpins_slide, "pin mode saved");
    EXPECT(taskbarconfig::readPins(settings) == pins, "pins untouched");
    layout->setCurrentIndex(0);
    EXPECT(buttonWidth->isEnabled(), "labelled again");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    QApplication app(argc, argv);
    applyRepoTheme("Round-Dark");
    testPage();
    return foresttest::finish("taskbar_settings_test");
}
