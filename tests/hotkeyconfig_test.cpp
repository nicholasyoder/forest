// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "library/forestbus/forestbus.h"
#include "library/hotkeyconfig/hotkeyconfig.h"

#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>

#include <xkbcommon/xkbcommon-keysyms.h>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);

    // parseDBusAction / formatDBusAction round-trips including '=' inside arg.
    {
        EXPECT(!hotkeyconfig::parseDBusAction("qterminal").has_value(), "plain command is not a DBUS action");
        EXPECT(!hotkeyconfig::parseDBusAction("").has_value(), "empty string is not a DBUS action");

        DBusHotkeyAction in;
        in.systemBus = false;
        in.service = "org.forest";
        in.path = "/org/forest/displays";
        in.interface = "org.forest.displays";
        in.method = "applyProfile";
        in.arg = "key=value=extra";

        const QString formatted = hotkeyconfig::formatDBusAction(in);
        const auto parsed = hotkeyconfig::parseDBusAction(formatted);
        EXPECT(parsed.has_value(), "formatted DBUS action parses back");
        if (parsed) {
            EXPECT(!parsed->systemBus, "Session bus preserved");
            EXPECT(parsed->service == in.service, "service preserved");
            EXPECT(parsed->path == in.path, "path preserved");
            EXPECT(parsed->interface == in.interface, "interface preserved");
            EXPECT(parsed->method == in.method, "method preserved");
            EXPECT(parsed->arg == "key=value=extra", "arg containing '=' preserved");
            EXPECT(parsed->sameTarget(in), "round-trip satisfies sameTarget()");
        }

        // System bus round-trip without arg.
        DBusHotkeyAction sys;
        sys.systemBus = true;
        sys.service = "org.freedesktop.login1";
        sys.path = "/org/freedesktop/login1";
        sys.interface = "org.freedesktop.login1.Manager";
        sys.method = "Suspend";
        const auto parsedSys = hotkeyconfig::parseDBusAction(hotkeyconfig::formatDBusAction(sys));
        EXPECT(parsedSys && parsedSys->systemBus && parsedSys->arg.isEmpty(), "System bus round-trip");
        EXPECT(parsedSys && !parsedSys->sameTarget(in), "System vs Session bus differ");
    }

    // sameTarget(): empty interface on either side matches any interface; different arg/method does not.
    {
        DBusHotkeyAction a;
        a.service = "org.forest";
        a.path = "/org/forest/panel/mainmenu";
        a.interface = "org.forest.panel.mainmenu";
        a.method = "togglemenu";

        DBusHotkeyAction legacy = a;
        legacy.interface.clear();
        EXPECT(a.sameTarget(legacy) && legacy.sameTarget(a), "empty interface matches named interface");

        DBusHotkeyAction otherIface = a;
        otherIface.interface = "org.forest.other";
        EXPECT(!a.sameTarget(otherIface), "mismatched non-empty interfaces do not match");

        DBusHotkeyAction otherArg = a;
        otherArg.arg = "x";
        EXPECT(!a.sameTarget(otherArg), "different args do not match");
    }

    // takesActivationToken() matches built-ins that take tokens (even without interface) and rejects others.
    {
        const auto mainMenu = hotkeyconfig::parseDBusAction(
            "DBUS:bus=Session,service=org.forest,path=/org/forest/panel/mainmenu,method=togglemenu");
        const auto clipboard = hotkeyconfig::parseDBusAction(
            "DBUS:bus=Session,service=org.forest,path=/org/forest/panel/clipboard,interface=org.forest.panel.clipboard,method=toggle");
        const auto volume = hotkeyconfig::parseDBusAction(
            "DBUS:bus=Session,service=org.forest,path=/org/forest/volume,interface=org.forest.volume,method=volumeUp");
        EXPECT(mainMenu && hotkeyconfig::takesActivationToken(*mainMenu), "mainmenu togglemenu takes activation token");
        EXPECT(clipboard && hotkeyconfig::takesActivationToken(*clipboard), "panel clipboard toggle takes activation token");
        EXPECT(volume && !hotkeyconfig::takesActivationToken(*volume), "volumeUp does not take activation token");
    }

    // Trigger conversion, parsing, matching, refusal, display, and QSettings fallback.
    {
        EXPECT(hotkeyconfig::triggerFromKeysym(Qt::ControlModifier | Qt::ShiftModifier, XKB_KEY_ISO_Left_Tab)
                == "CTRL+SHIFT+tab",
            "ISO_Left_Tab normalized to tab");
        EXPECT(hotkeyconfig::triggerFromKeysym(Qt::MetaModifier, XKB_KEY_L) == "LOGO+l",
            "uppercase keysym lowercased in trigger");
        EXPECT(hotkeyconfig::triggerFromLegacy("Meta") == "LOGO", "legacy bare Meta -> LOGO");
        EXPECT(hotkeyconfig::triggerFromLegacy("Ctrl+Esc") == "CTRL+escape", "legacy Ctrl+Esc -> CTRL+escape");
        EXPECT(hotkeyconfig::triggerFromLegacy("Volume Mute") == "xf86audiomute", "legacy Volume Mute -> xf86audiomute");

        EXPECT(hotkeyconfig::triggerDisplay("LOGO") == "Meta", "LOGO displays as Meta");
        EXPECT(hotkeyconfig::triggerDisplay("CTRL+LOGO+s") == "Ctrl+Meta+S", "chord display formatting");
        EXPECT(hotkeyconfig::triggerDisplay("ALT+space") == "Alt+Space", "lowercase key names are capitalized");
        EXPECT(hotkeyconfig::triggerDisplay("+a") == "+A", "triggerDisplay handles empty modifier part safely");
        EXPECT(hotkeyconfig::triggerDisplay("").isEmpty(), "triggerDisplay handles empty string safely");

        EXPECT(hotkeyconfig::triggerRefusal("LOGO").isEmpty(), "bare LOGO allowed");
        EXPECT(hotkeyconfig::triggerRefusal("CTRL+escape").isEmpty(), "CTRL+escape allowed");
        EXPECT(hotkeyconfig::triggerRefusal("xf86audiomute").isEmpty(), "XF86 media key allowed without modifier");
        EXPECT(hotkeyconfig::triggerRefusal("f12").isEmpty(), "F-key allowed without modifier");
        EXPECT(!hotkeyconfig::triggerRefusal("a").isEmpty(), "bare letter refused");
        EXPECT(!hotkeyconfig::triggerRefusal("SHIFT+a").isEmpty(), "SHIFT+letter refused");
        EXPECT(!hotkeyconfig::triggerRefusal("CTRL+").isEmpty(), "trailing plus refused");

        const auto parsed = hotkeyconfig::parseTrigger("CTRL+SHIFT+tab");
        EXPECT(parsed.has_value(), "parseTrigger succeeds for CTRL+SHIFT+tab");
        if (parsed) {
            EXPECT(hotkeyconfig::triggerMatches(*parsed, Qt::ControlModifier | Qt::ShiftModifier, XKB_KEY_ISO_Left_Tab),
                "triggerMatches normalizes ISO_Left_Tab");
            EXPECT(!hotkeyconfig::triggerMatches(*parsed, Qt::ControlModifier, XKB_KEY_Tab),
                "triggerMatches checks modifier set");
        }
        const auto bareLogo = hotkeyconfig::parseTrigger("LOGO");
        EXPECT(bareLogo && bareLogo->modifiers == Qt::MetaModifier && bareLogo->keysym == 0,
            "parseTrigger parses bare LOGO");
        EXPECT(!hotkeyconfig::parseTrigger("UNKNOWNMOD+a").has_value(), "unknown modifier rejected");
        EXPECT(!hotkeyconfig::parseTrigger("CTRL+not_a_real_keysym_xyz").has_value(), "unknown keysym rejected");

        QTemporaryDir dir;
        EXPECT(dir.isValid(), "temp dir for readTrigger");
        QSettings s(dir.filePath("Forest.conf"), QSettings::IniFormat);
        s.setValue("a/keysequence", "Meta+L");
        s.setValue("b/trigger", "LOGO+d");
        s.setValue("b/keysequence", "Meta+X");
        s.beginGroup("a");
        EXPECT(hotkeyconfig::readTrigger(s) == "LOGO+l", "readTrigger falls back to converted legacy keysequence");
        s.endGroup();
        s.beginGroup("b");
        EXPECT(hotkeyconfig::readTrigger(s) == "LOGO+d", "readTrigger prefers trigger over legacy keysequence");
        s.endGroup();
    }

    return foresttest::finish("hotkeyconfig");
}
