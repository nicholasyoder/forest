// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "library/hotkeyconfig/compositorkeys.h"
#include "library/hotkeyconfig/hotkeyconfig.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>

static void write(const QString &path, const QByteArray &contents) {
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    EXPECT(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "open fixture");
    file.write(contents);
}

static QByteArray description(const QByteArray &config, const QByteArray &dropins) {
    return R"({"service": "org.example.Compositor", "group": "Keybindings", "config": ")" + config
        + R"(", "dropins": ")" + dropins + R"(", "actions": [
        {"id": "snap-left", "description": "Snap left", "trigger": "LOGO+left"},
        {"id": "snap-top", "description": "Snap top", "trigger": ""},
        {"id": "close", "description": "Close", "trigger": "ALT+f4"},
        {"description": "No id"}],
        "reserved": [{"description": "Switch windows", "trigger": "ALT+tab"}]})";
}

int main(int argc, char **argv) {
    QTemporaryDir dir;
    const QString config = dir.filePath("config");
    const QString dropins = dir.filePath("conf.d");
    qputenv("XDG_CONFIG_HOME", config.toUtf8());
    qputenv("XDG_DATA_HOME", dir.filePath("data").toUtf8());
    qputenv("XDG_DATA_DIRS", dir.filePath("none").toUtf8());
    QCoreApplication app(argc, argv);
    const QByteArray json = description("Comp/Comp.conf", dropins.toUtf8());

    // Malformed or path-escaping descriptions are refused.
    EXPECT(!compositorkeys::parse("", config), "empty");
    EXPECT(!compositorkeys::parse("{\"service\": \"a\"}", config), "missing fields");
    EXPECT(!compositorkeys::parse(description("/etc/passwd", ""), config), "absolute config path");
    EXPECT(!compositorkeys::parse(description("x/../../y", ""), config), "config outside the config dir");

    auto keys = compositorkeys::parse(json, config);
    EXPECT(keys.has_value(), "parses");
    if (!keys) return foresttest::finish("compositorkeys");
    EXPECT(keys->actions.size() == 3, "entry without an id skipped");
    EXPECT(keys->reserved.size() == 1, "reserved triggers read");
    EXPECT(keys->configFile == config + "/Comp/Comp.conf", "config resolved");

    // Drop-ins change the default; the user's file overrides it, empty = off.
    write(dropins + "/50-shell.conf", "[Keybindings]\nsnap-top=LOGO+t\n");
    write(keys->configFile, "[Outputs]\nDP-1\\scale=1.5\n[Keybindings]\nclose=\n");
    compositorkeys::readTriggers(*keys);
    EXPECT(keys->actions[0].trigger == "LOGO+left" && !keys->actions[0].customized(), "untouched default");
    EXPECT(keys->actions[1].trigger == "LOGO+t" && !keys->actions[1].customized(), "drop-in default");
    EXPECT(keys->actions[2].trigger.isEmpty() && keys->actions[2].customized(), "turned off by the user");

    // Writes keep the rest of the file; going back to the default removes the key.
    EXPECT(compositorkeys::setTrigger(*keys, keys->actions[0], "CTRL+LOGO+h"), "write");
    EXPECT(compositorkeys::setTrigger(*keys, keys->actions[2], "ALT+f4"), "reset");
    {
        QSettings settings(keys->configFile, QSettings::IniFormat);
        EXPECT(settings.value("Keybindings/snap-left") == "CTRL+LOGO+h", "override written");
        EXPECT(!settings.contains("Keybindings/close"), "reset removes the key");
        EXPECT(settings.value("Outputs/DP-1/scale") == "1.5", "other groups kept");
    }

    // Installed but not running (e.g. Forest on another compositor): nothing to show.
    write(dir.filePath("data/compositor-keybindings/comp.json"), json);
    EXPECT(!compositorkeys::load(), "ignored while the compositor isn't running");
    EXPECT(QDBusConnection::sessionBus().registerService("org.example.Compositor"), "own the name");
    const auto loaded = compositorkeys::load();
    EXPECT(loaded && loaded->actions[0].trigger == "CTRL+LOGO+h", "loaded once it runs");

    EXPECT(hotkeyconfig::sameTrigger("CTRL+ALT+Left", "ALT+CTRL+left"), "order and case don't matter");
    EXPECT(!hotkeyconfig::sameTrigger("LOGO", "LOGO+l"), "tap differs from a chord");
    EXPECT(!hotkeyconfig::sameTrigger("", ""), "unset never clashes");

    return foresttest::finish("compositorkeys");
}
