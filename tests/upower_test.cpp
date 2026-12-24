// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "dbus_fakes.h"

#include "upowerbackend.h"

#include <QCoreApplication>
#include <QDBusMetaType>

#include <map>
#include <memory>

using foresttest::FakeObject;
using foresttest::FakePeer;
using foresttest::processFor;
using foresttest::waitFor;

namespace {

constexpr char service[] = "org.freedesktop.UPower";
constexpr char root[] = "/org/freedesktop/UPower";

QString devicePath(const QString &name) { return QString(root) + "/devices/" + name; }

class FakeUPower {
public:
    FakeUPower() : peer("upower")
    {
        peer.bus().registerVirtualObject(root, &daemon);
        updateList();
        // As UPower does on a computer without a battery.
        set("DisplayDevice", {{"Type", 0u}, {"IsPresent", false}, {"PowerSupply", true}});
    }

    void start() { EXPECT(peer.bus().registerService(service), "own the name"); }

    void set(const QString &name, const QVariantMap &properties)
    {
        auto &device = devices[name];
        if (!device) {
            device = std::make_unique<FakeObject>();
            peer.bus().registerVirtualObject(devicePath(name), device.get());
        }
        device->properties = properties;
        updateList();
    }

    void add(const QString &name, const QVariantMap &properties)
    {
        set(name, properties);
        emitOnRoot("DeviceAdded", name);
    }

    void remove(const QString &name)
    {
        peer.bus().unregisterObject(devicePath(name));
        devices.erase(name);
        updateList();
        emitOnRoot("DeviceRemoved", name);
    }

    void change(const QString &name, const QVariantMap &changed)
    {
        devices.at(name)->properties.insert(changed);
        QDBusMessage signal = QDBusMessage::createSignal(devicePath(name), "org.freedesktop.DBus.Properties",
                                                         "PropertiesChanged");
        signal << "org.freedesktop.UPower.Device" << changed << QStringList();
        peer.bus().send(signal);
    }

private:
    void emitOnRoot(const QString &signalName, const QString &device)
    {
        QDBusMessage signal = QDBusMessage::createSignal(root, service, signalName);
        signal << QVariant::fromValue(QDBusObjectPath(devicePath(device)));
        peer.bus().send(signal);
    }

    void updateList()
    {
        QList<QDBusObjectPath> paths;
        for (const auto &device : devices)
            if (device.first != "DisplayDevice")
                paths.append(QDBusObjectPath(devicePath(device.first)));
        daemon.replies["EnumerateDevices"] = {QVariant::fromValue(paths)};
    }

    // Before the peer, which must disconnect first.
    FakeObject daemon;
    std::map<QString, std::unique_ptr<FakeObject>> devices;
    FakePeer peer;
};

QStringList names(const QList<BatteryInfo> &batteries)
{
    QStringList list;
    for (const BatteryInfo &battery : batteries)
        list.append(battery.displayName());
    return list;
}

const QVariantMap laptop{{"Type", 2u}, {"PowerSupply", true}, {"IsPresent", true}, {"Percentage", 64.0},
                         {"State", 2u}, {"TimeToEmpty", qlonglong(7500)}, {"Model", "DELL 0XYZ"}, {"BatteryLevel", 1u}};
// Bluetooth headsets have a level but claim not to be present.
const QVariantMap headset{{"Type", 17u}, {"PowerSupply", false}, {"IsPresent", false}, {"Percentage", 80.0},
                          {"Model", "Headset"}, {"Vendor", "Acme"}, {"Serial", "AA:BB"}, {"BatteryLevel", 1u}};
// Some mice only have a rough level.
const QVariantMap mouse{{"Type", 5u}, {"PowerSupply", false}, {"IsPresent", true}, {"Percentage", 55.0},
                        {"Model", "Mouse"}, {"NativePath", "hidpp_battery_0"}, {"BatteryLevel", 3u}};

void testDevices()
{
    UPowerBackend backend(nullptr, QDBusConnection::sessionBus());
    backend.start();
    processFor(50);
    EXPECT(!backend.hasSystemBattery() && backend.peripheralBatteries().isEmpty(), "nothing without UPower");

    FakeUPower upower;
    upower.set("line_power_AC", {{"Type", 1u}, {"PowerSupply", true}});
    upower.set("headset", headset);
    upower.set("mouse", mouse);
    upower.start();
    EXPECT(waitFor([&] { return backend.peripheralBatteries().size() == 2; }), "read once UPower appears");
    EXPECT(names(backend.peripheralBatteries()) == QStringList({"Headset", "Mouse"}), "peripherals, by name");
    EXPECT(!backend.hasSystemBattery(), "no battery on a desktop");
    if (backend.peripheralBatteries().size() == 2) {
        const BatteryInfo first = backend.peripheralBatteries().at(0);
        const BatteryInfo second = backend.peripheralBatteries().at(1);
        EXPECT(first.levelText() == "80%" && !first.isCoarse(), "exact level");
        EXPECT(second.levelText() == "Low" && second.effectivePercentage() == 15.0, "rough level");
        EXPECT(first.stableId() == "serial:Acme:AA:BB" && second.stableId() == "native:hidpp_battery_0", "ids");
    }

    upower.add("battery_BAT0", laptop);
    EXPECT(waitFor([&] { return backend.hasSystemBattery(); }), "battery added");
    EXPECT(names(backend.systemBatteries()) == QStringList({"Battery"}), "part number not shown");
    upower.change("battery_BAT0", {{"Percentage", 63.0}, {"State", 1u}});
    const auto battery = [&] { return backend.systemBatteries().value(0); };
    EXPECT(waitFor([&] { return battery().percentage == 63.0; }), "level followed");
    EXPECT(battery().isCharging() && battery().timeToEmpty == 7500, "other properties kept");

    // A headset without a level yet isn't listed, and is once it has one.
    upower.add("new", {{"Type", 17u}, {"PowerSupply", false}, {"IsPresent", false}, {"Percentage", 0.0}, {"Model", "New"}});
    processFor(50);
    EXPECT(backend.peripheralBatteries().size() == 2, "no level yet");
    upower.change("new", {{"Percentage", 90.0}});
    EXPECT(waitFor([&] { return backend.peripheralBatteries().size() == 3; }), "listed with its level");

    upower.remove("new");
    upower.remove("headset");
    EXPECT(waitFor([&] { return names(backend.peripheralBatteries()) == QStringList({"Mouse"}); }), "removed");
}

void testRestart()
{
    UPowerBackend backend(nullptr, QDBusConnection::sessionBus());
    {
        FakeUPower upower;
        upower.set("battery_BAT0", laptop);
        upower.start();
        backend.start();
        EXPECT(waitFor([&] { return backend.hasSystemBattery(); }), "battery read at startup");
    }
    EXPECT(waitFor([&] { return !backend.hasSystemBattery(); }), "cleared when UPower stops");
    FakeUPower upower;
    upower.set("battery_BAT0", laptop);
    upower.start();
    EXPECT(waitFor([&] { return backend.hasSystemBattery(); }), "read again when it's back");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<QList<QDBusObjectPath>>();
    testDevices();
    testRestart();
    return foresttest::finish("upower_test");
}
