// SPDX-License-Identifier: LGPL-3.0-or-later

#include "hardwareinfo.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTextStream>
#include <QThread>

#include <algorithm>
#include <memory>
#include <optional>
#include <libudev.h>

namespace {

using UdevPtr = std::unique_ptr<udev, decltype(&udev_unref)>;
using UdevEnumPtr = std::unique_ptr<udev_enumerate, decltype(&udev_enumerate_unref)>;
using UdevDevPtr = std::unique_ptr<udev_device, decltype(&udev_device_unref)>;

QString read_trimmed(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    return QString::fromUtf8(file.readAll()).trimmed();
}

QByteArray read_bytes(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

QString clean_dmi(const QString &raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty())
        return {};
    static const QSet<QString> placeholders = {
        "to be filled by o.e.m.",
        "default string",
        "not specified",
        "not applicable",
        "none",
        "n/a",
        "invalid",
        "system manufacturer",
        "system product name",
        "system version",
        "base board manufacturer",
        "base board product name",
        "base board version",
        "chassis manufacturer",
        "chassis version",
        "type1productconfigid",
    };
    if (placeholders.contains(s.toLower()))
        return {};
    return s;
}

QString decode_chassis_type(const QString &raw) {
    bool ok = false;
    int code = raw.trimmed().toInt(&ok);
    if (!ok)
        return {};
    switch (code) {
    case 3:  return "Desktop";
    case 4:  return "Low Profile Desktop";
    case 5:  return "Pizza Box";
    case 6:  return "Mini Tower";
    case 7:  return "Tower";
    case 8:  return "Portable";
    case 9:  return "Laptop";
    case 10: return "Notebook";
    case 11: return "Hand Held";
    case 12: return "Docking Station";
    case 13: return "All in One";
    case 14: return "Sub Notebook";
    case 15: return "Space-saving";
    case 16: return "Lunch Box";
    case 17: return "Main Server Chassis";
    case 23: return "Rack Mount Chassis";
    case 24: return "Sealed-case PC";
    case 30: return "Tablet";
    case 31: return "Convertible";
    case 32: return "Detachable";
    case 33: return "IoT Gateway";
    case 34: return "Embedded PC";
    case 35: return "Mini PC";
    case 36: return "Stick PC";
    default: return {};
    }
}

// Decodes udev *_ENC values (e.g. \x20 -> space, \x2c -> comma).
QString unescape_udev(const QString &enc) {
    QByteArray in = enc.toUtf8();
    QByteArray out;
    out.reserve(in.size());
    for (int i = 0; i < in.size(); ++i) {
        if (in[i] == '\\' && i + 3 < in.size() && in[i + 1] == 'x') {
            bool ok = false;
            int byte = in.mid(i + 2, 2).toInt(&ok, 16);
            if (ok) {
                out.append(static_cast<char>(byte));
                i += 3;
                continue;
            }
        }
        out.append(in[i]);
    }
    return QString::fromUtf8(out).simplified();
}

QString udev_prop(udev_device *dev, const char *key) {
    const char *v = udev_device_get_property_value(dev, key);
    return v ? QString::fromUtf8(v).trimmed() : QString();
}

QString udev_attr(udev_device *dev, const char *key) {
    const char *v = udev_device_get_sysattr_value(dev, key);
    return v ? QString::fromUtf8(v).trimmed() : QString();
}

QString udev_model_string(udev_device *dev, const char *db_key, const char *enc_key, const char *plain_key) {
    if (db_key) {
        QString v = udev_prop(dev, db_key);
        if (!v.isEmpty())
            return v;
    }
    if (enc_key) {
        QString v = udev_prop(dev, enc_key);
        if (!v.isEmpty())
            return unescape_udev(v);
    }
    if (plain_key) {
        QString v = udev_prop(dev, plain_key);
        if (!v.isEmpty())
            return v.replace('_', ' ').simplified();
    }
    return {};
}

// First "<key>: value" line of a /proc file (read whole: /proc reports size 0).
QString proc_value(const QString &path, const QString &key) {
    const QList<QByteArray> lines = read_bytes(path).split('\n');
    for (const QByteArray &raw : lines) {
        const QString line = QString::fromUtf8(raw);
        if (!line.startsWith(key))
            continue;
        int colon = line.indexOf(':');
        if (colon >= 0)
            return line.mid(colon + 1).trimmed();
    }
    return {};
}

// EFI variables start with a 4-byte attribute header followed by the payload.
std::optional<int> read_efivar_byte(const QString &name) {
    const QString path = QStringLiteral("/sys/firmware/efi/efivars/%1-8be4df61-93ca-11d2-aa0d-00e098032b8c").arg(name);
    const QByteArray data = read_bytes(path);
    if (data.size() < 5)
        return std::nullopt;
    return static_cast<unsigned char>(data[4]);
}

HardwareInfo::Firmware collect_firmware() {
    HardwareInfo::Firmware fw;
    fw.vendor = clean_dmi(read_trimmed("/sys/class/dmi/id/bios_vendor"));
    fw.version = clean_dmi(read_trimmed("/sys/class/dmi/id/bios_version"));
    fw.release = clean_dmi(read_trimmed("/sys/class/dmi/id/bios_release"));
    fw.date = clean_dmi(read_trimmed("/sys/class/dmi/id/bios_date"));

    if (QDir("/sys/firmware/efi").exists()) {
        const QString bits = read_trimmed("/sys/firmware/efi/fw_platform_size");
        fw.boot_mode = (bits == "64" || bits == "32") ? QString("UEFI (%1-bit)").arg(bits) : QString("UEFI");

        auto sb = read_efivar_byte("SecureBoot");
        if (sb.has_value())
            fw.secure_boot = *sb == 1 ? "Enabled" : "Disabled";

        auto deployed = read_efivar_byte("DeployedMode");
        auto audit = read_efivar_byte("AuditMode");
        auto setup = read_efivar_byte("SetupMode");
        if (deployed.value_or(0) == 1)
            fw.secure_boot_mode = "Deployed Mode";
        else if (audit.value_or(0) == 1)
            fw.secure_boot_mode = "Audit Mode";
        else if (setup.has_value())
            fw.secure_boot_mode = *setup == 1 ? "Setup Mode" : "User Mode";
    } else if (QDir("/sys/firmware/devicetree").exists()) {
        fw.boot_mode = "Device Tree";
    } else {
        fw.boot_mode = "Legacy BIOS";
    }
    return fw;
}

QString format_cache_size(const QString &raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty())
        return {};
    qint64 bytes = 0;
    bool ok = false;
    if (s.endsWith('K', Qt::CaseInsensitive))
        bytes = s.left(s.size() - 1).toLongLong(&ok) * 1024;
    else if (s.endsWith('M', Qt::CaseInsensitive))
        bytes = s.left(s.size() - 1).toLongLong(&ok) * 1024 * 1024;
    else
        bytes = s.toLongLong(&ok);
    if (!ok || bytes <= 0)
        return s;
    return QLocale().formattedDataSize(bytes, 0);
}

HardwareInfo::Cpu collect_cpu() {
    HardwareInfo::Cpu cpu;
    cpu.architecture = QSysInfo::currentCpuArchitecture();

    const QList<QByteArray> lines = read_bytes("/proc/cpuinfo").split('\n');
    QSet<QPair<int, int>> core_ids;
    int current_phys = 0;
    int current_core = -1;
    bool have_phys = false;
    int reported_cores = 0;
    double max_mhz = 0.0;

    auto flush_core = [&] {
        if (current_core >= 0)
            core_ids.insert({have_phys ? current_phys : 0, current_core});
        current_phys = 0;
        current_core = -1;
        have_phys = false;
    };

    for (const QByteArray &raw : lines) {
        const QString line = QString::fromUtf8(raw);
        if (line.trimmed().isEmpty()) {
            flush_core();
            continue;
        }
        int colon = line.indexOf(':');
        if (colon < 0)
            continue;
        const QString key = line.left(colon).trimmed();
        const QString val = line.mid(colon + 1).trimmed();

        if (key == "processor") {
            cpu.logical_processors++;
        } else if (cpu.model.isEmpty() && (key == "model name" || key == "Hardware" || key == "Processor")) {
            cpu.model = val;
        } else if (key == "physical id") {
            current_phys = val.toInt();
            have_phys = true;
        } else if (key == "core id") {
            current_core = val.toInt();
        } else if (key == "cpu cores" && reported_cores == 0) {
            reported_cores = val.toInt();
        } else if (key == "cpu MHz") {
            max_mhz = std::max(max_mhz, val.toDouble());
        }
    }
    flush_core();

    if (!core_ids.isEmpty())
        cpu.physical_cores = core_ids.size();
    else if (reported_cores > 0)
        cpu.physical_cores = reported_cores;

    if (cpu.logical_processors == 0)
        cpu.logical_processors = QThread::idealThreadCount();

    qint64 max_khz = read_trimmed("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq").toLongLong();
    if (max_khz > 0)
        cpu.max_freq_khz = max_khz;
    else if (max_mhz > 0.0)
        cpu.max_freq_khz = static_cast<qint64>(max_mhz * 1000.0);

    // Pick the highest-level CPU cache reported for cpu0 (typically L3).
    int best_level = 0;
    QString best_size;
    QDir cache_dir("/sys/devices/system/cpu/cpu0/cache");
    for (const QString &entry : cache_dir.entryList({"index*"}, QDir::Dirs)) {
        int level = read_trimmed(cache_dir.filePath(entry + "/level")).toInt();
        const QString size = read_trimmed(cache_dir.filePath(entry + "/size"));
        if (level > best_level && !size.isEmpty()) {
            best_level = level;
            best_size = size;
        }
    }
    if (best_level > 0)
        cpu.cache = QString("L%1 %2").arg(best_level).arg(format_cache_size(best_size));

    return cpu;
}

HardwareInfo::Memory collect_memory() {
    HardwareInfo::Memory mem;
    const QList<QByteArray> lines = read_bytes("/proc/meminfo").split('\n');
    for (const QByteArray &raw : lines) {
        const QString line = QString::fromUtf8(raw);
        if (line.startsWith("MemTotal:"))
            mem.usable_bytes = line.mid(9).trimmed().split(' ', Qt::SkipEmptyParts).value(0).toLongLong() * 1024;
        else if (line.startsWith("SwapTotal:"))
            mem.swap_bytes = line.mid(10).trimmed().split(' ', Qt::SkipEmptyParts).value(0).toLongLong() * 1024;
    }
    return mem;
}

QList<HardwareInfo::Gpu> collect_gpus(udev *u) {
    QList<HardwareInfo::Gpu> gpus;
    if (u) {
        UdevEnumPtr en(udev_enumerate_new(u), udev_enumerate_unref);
        udev_enumerate_add_match_subsystem(en.get(), "pci");
        udev_enumerate_scan_devices(en.get());

        udev_list_entry *entry = nullptr;
        udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(en.get())) {
            const char *path = udev_list_entry_get_name(entry);
            UdevDevPtr dev(udev_device_new_from_syspath(u, path), udev_device_unref);
            if (!dev)
                continue;

            bool ok = false;
            unsigned int pci_class = udev_prop(dev.get(), "PCI_CLASS").toUInt(&ok, 16);
            if (!ok || (pci_class >> 16) != 0x03)
                continue;

            HardwareInfo::Gpu gpu;
            gpu.vendor = udev_prop(dev.get(), "ID_VENDOR_FROM_DATABASE");
            gpu.name = udev_prop(dev.get(), "ID_MODEL_FROM_DATABASE");
            if (gpu.name.isEmpty())
                gpu.name = udev_prop(dev.get(), "PCI_ID");
            const char *drv = udev_device_get_driver(dev.get());
            if (drv)
                gpu.driver = QString::fromUtf8(drv);
            gpu.slot = udev_prop(dev.get(), "PCI_SLOT_NAME");
            gpu.boot_vga = (udev_attr(dev.get(), "boot_vga") == "1");

            qint64 vram = udev_attr(dev.get(), "mem_info_vram_total").toLongLong();
            if (vram <= 0)
                vram = udev_attr(dev.get(), "lmem_total_bytes").toLongLong();
            gpu.vram_bytes = vram;

            gpus.append(gpu);
        }
    }

    // Fallback for non-PCI GPUs (e.g. ARM SBCs).
    if (gpus.isEmpty()) {
        QDir drm_dir("/sys/class/drm");
        for (const QString &entry : drm_dir.entryList({"card*"}, QDir::Dirs | QDir::System)) {
            if (entry.contains('-'))
                continue;
            QFileInfo drv_link(drm_dir.filePath(entry + "/device/driver"));
            if (!drv_link.exists())
                continue;
            HardwareInfo::Gpu gpu;
            gpu.driver = QFileInfo(drv_link.canonicalFilePath()).fileName();
            gpu.name = gpu.driver;
            gpus.append(gpu);
        }
    }

    std::stable_sort(gpus.begin(), gpus.end(), [](const HardwareInfo::Gpu &a, const HardwareInfo::Gpu &b) {
        if (a.boot_vga != b.boot_vga)
            return a.boot_vga;
        return a.slot < b.slot;
    });
    return gpus;
}

// Walks partition and dm/md slave links in /sys/class/block to find the physical disk backing path.
QString resolve_root_disk_name(const QString &mount_device) {
    QString dev_path = mount_device;
    int bracket = dev_path.indexOf('[');
    if (bracket >= 0)
        dev_path = dev_path.left(bracket);
    if (!dev_path.startsWith("/dev/"))
        return {};

    QString canonical = QFileInfo(dev_path).canonicalFilePath();
    if (canonical.isEmpty())
        canonical = dev_path;
    QString name = QFileInfo(canonical).fileName();

    for (int depth = 0; depth < 8 && !name.isEmpty(); ++depth) {
        const QString sys_block = "/sys/class/block/" + name;
        if (!QFileInfo::exists(sys_block))
            break;

        // Partition: parent directory in sysfs is the parent disk.
        if (QFileInfo::exists(sys_block + "/partition")) {
            QString target = QFileInfo(sys_block).canonicalFilePath();
            QString parent = QFileInfo(QFileInfo(target).path()).fileName();
            if (parent.isEmpty() || parent == name)
                break;
            name = parent;
            continue;
        }

        // Device-mapper / LUKS / LVM / RAID: descend into the backing slave.
        QDir slaves(sys_block + "/slaves");
        const QStringList list = slaves.entryList(QDir::NoDotAndDotDot | QDir::AllEntries);
        if (!list.isEmpty()) {
            name = list.first();
            continue;
        }
        break;
    }
    return name;
}

QList<HardwareInfo::Disk> collect_disks(udev *u, const QString &root_disk_name) {
    QList<HardwareInfo::Disk> disks;
    if (!u)
        return disks;

    UdevEnumPtr en(udev_enumerate_new(u), udev_enumerate_unref);
    udev_enumerate_add_match_subsystem(en.get(), "block");
    udev_enumerate_add_match_property(en.get(), "DEVTYPE", "disk");
    udev_enumerate_scan_devices(en.get());

    udev_list_entry *entry = nullptr;
    udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(en.get())) {
        const char *path = udev_list_entry_get_name(entry);
        UdevDevPtr dev(udev_device_new_from_syspath(u, path), udev_device_unref);
        if (!dev)
            continue;

        const QString devpath = QString::fromUtf8(udev_device_get_devpath(dev.get()));
        if (devpath.startsWith("/devices/virtual/"))
            continue;

        qint64 sectors = udev_attr(dev.get(), "size").toLongLong();
        if (sectors <= 0)
            continue;

        HardwareInfo::Disk disk;
        disk.device = QString::fromUtf8(udev_device_get_sysname(dev.get()));
        disk.size_bytes = sectors * 512;
        disk.model = udev_model_string(dev.get(), nullptr, "ID_MODEL_ENC", "ID_MODEL");
        if (disk.model.isEmpty())
            disk.model = udev_attr(dev.get(), "device/model").simplified();
        if (disk.model.isEmpty())
            disk.model = disk.device;

        const QString bus = udev_prop(dev.get(), "ID_BUS");
        if (disk.device.startsWith("nvme"))
            disk.transport = "NVMe";
        else if (bus == "usb")
            disk.transport = "USB";
        else if (udev_prop(dev.get(), "ID_ATA_SATA") == "1")
            disk.transport = "SATA";
        else if (bus == "ata")
            disk.transport = "ATA";
        else if (disk.device.startsWith("vd"))
            disk.transport = "VirtIO";
        else if (disk.device.startsWith("mmcblk"))
            disk.transport = "MMC/SD";
        else if (bus == "scsi")
            disk.transport = "SCSI";

        const QString rota = udev_attr(dev.get(), "queue/rotational");
        if (disk.transport != "USB" && disk.transport != "MMC/SD") {
            if (rota == "0")
                disk.media_type = "SSD";
            else if (rota == "1")
                disk.media_type = "HDD";
        }

        disk.is_root = (!root_disk_name.isEmpty() && disk.device == root_disk_name);
        disks.append(disk);
    }

    std::stable_sort(disks.begin(), disks.end(), [](const HardwareInfo::Disk &a, const HardwareInfo::Disk &b) {
        if (a.is_root != b.is_root)
            return a.is_root;
        return a.device < b.device;
    });
    return disks;
}

QList<HardwareInfo::Network> collect_networks(udev *u) {
    QList<HardwareInfo::Network> nets;
    QDir net_dir("/sys/class/net");
    for (const QString &iface : net_dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString path = net_dir.filePath(iface);
        if (QFileInfo(path).canonicalFilePath().startsWith("/sys/devices/virtual/"))
            continue;

        HardwareInfo::Network net;
        net.interface_name = iface;
        net.type = QFileInfo::exists(path + "/wireless") ? "Wi-Fi" : "Ethernet";
        net.mac = read_trimmed(path + "/address");
        net.state = read_trimmed(path + "/operstate");
        if (net.state == "up") {
            int speed = read_trimmed(path + "/speed").toInt();
            if (speed > 0)
                net.speed_mbps = speed;
        }

        if (u) {
            const QString dev_path = QFileInfo(path + "/device").canonicalFilePath();
            if (!dev_path.isEmpty()) {
                UdevDevPtr dev(udev_device_new_from_syspath(u, dev_path.toUtf8().constData()), udev_device_unref);
                if (dev) {
                    net.vendor = udev_model_string(dev.get(), "ID_VENDOR_FROM_DATABASE", "ID_VENDOR_ENC", "ID_VENDOR");
                    net.model = udev_model_string(dev.get(), "ID_MODEL_FROM_DATABASE", "ID_MODEL_ENC", "ID_MODEL");
                    const char *drv = udev_device_get_driver(dev.get());
                    if (drv)
                        net.driver = QString::fromUtf8(drv);
                }
            }
        }
        nets.append(net);
    }
    return nets;
}

QList<HardwareInfo::Audio> collect_audio() {
    QList<HardwareInfo::Audio> cards;
    const QList<QByteArray> lines = read_bytes("/proc/asound/cards").split('\n');
    static const QRegularExpression header_re(R"(^\s*\d+\s+\[[^\]]+\]:\s*(\S+)\s*-\s*(.+)$)");
    for (int i = 0; i < lines.size(); ++i) {
        const QString line = QString::fromUtf8(lines[i]);
        QRegularExpressionMatch m = header_re.match(line);
        if (!m.hasMatch())
            continue;
        HardwareInfo::Audio a;
        a.driver = m.captured(1).trimmed();
        a.name = m.captured(2).simplified();
        if (i + 1 < lines.size()) {
            const QString next = QString::fromUtf8(lines[i + 1]).simplified();
            if (!next.isEmpty() && !header_re.match(QString::fromUtf8(lines[i + 1])).hasMatch()) {
                a.detail = next;
                ++i;
            }
        }
        cards.append(a);
    }
    return cards;
}

QList<HardwareInfo::PciDevice> collect_pci_devices(udev *u) {
    QList<HardwareInfo::PciDevice> devices;
    if (!u)
        return devices;

    UdevEnumPtr en(udev_enumerate_new(u), udev_enumerate_unref);
    udev_enumerate_add_match_subsystem(en.get(), "pci");
    udev_enumerate_scan_devices(en.get());

    udev_list_entry *entry = nullptr;
    udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(en.get())) {
        const char *path = udev_list_entry_get_name(entry);
        UdevDevPtr dev(udev_device_new_from_syspath(u, path), udev_device_unref);
        if (!dev)
            continue;

        HardwareInfo::PciDevice p;
        p.slot = udev_prop(dev.get(), "PCI_SLOT_NAME");
        p.class_name = udev_prop(dev.get(), "ID_PCI_SUBCLASS_FROM_DATABASE");
        if (p.class_name.isEmpty())
            p.class_name = udev_prop(dev.get(), "ID_PCI_CLASS_FROM_DATABASE");
        p.vendor = udev_prop(dev.get(), "ID_VENDOR_FROM_DATABASE");
        p.model = udev_prop(dev.get(), "ID_MODEL_FROM_DATABASE");
        p.id = udev_prop(dev.get(), "PCI_ID");
        const char *drv = udev_device_get_driver(dev.get());
        if (drv)
            p.driver = QString::fromUtf8(drv);
        devices.append(p);
    }

    std::sort(devices.begin(), devices.end(), [](const HardwareInfo::PciDevice &a, const HardwareInfo::PciDevice &b) {
        return a.slot < b.slot;
    });
    return devices;
}

QList<HardwareInfo::UsbDevice> collect_usb_devices(udev *u) {
    QList<HardwareInfo::UsbDevice> devices;
    if (!u)
        return devices;

    UdevEnumPtr en(udev_enumerate_new(u), udev_enumerate_unref);
    udev_enumerate_add_match_subsystem(en.get(), "usb");
    udev_enumerate_add_match_property(en.get(), "DEVTYPE", "usb_device");
    udev_enumerate_scan_devices(en.get());

    udev_list_entry *entry = nullptr;
    udev_list_entry_foreach(entry, udev_enumerate_get_list_entry(en.get())) {
        const char *path = udev_list_entry_get_name(entry);
        UdevDevPtr dev(udev_device_new_from_syspath(u, path), udev_device_unref);
        if (!dev)
            continue;

        // Skip host controller root hubs (sysname "usb1", "usb2", ...).
        const QString sysname = QString::fromUtf8(udev_device_get_sysname(dev.get()));
        if (sysname.startsWith("usb") && !sysname.contains('-'))
            continue;

        HardwareInfo::UsbDevice usb;
        const QString bus = udev_prop(dev.get(), "BUSNUM");
        const QString num = udev_prop(dev.get(), "DEVNUM");
        if (!bus.isEmpty() && !num.isEmpty())
            usb.bus_device = QString("Bus %1 Device %2").arg(bus, num);
        else
            usb.bus_device = sysname;

        usb.vendor = udev_model_string(dev.get(), "ID_VENDOR_FROM_DATABASE", "ID_VENDOR_ENC", "ID_VENDOR");
        if (usb.vendor.isEmpty())
            usb.vendor = udev_attr(dev.get(), "manufacturer").simplified();

        usb.model = udev_model_string(dev.get(), "ID_MODEL_FROM_DATABASE", "ID_MODEL_ENC", "ID_MODEL");
        if (usb.model.isEmpty())
            usb.model = udev_attr(dev.get(), "product").simplified();

        const QString vid = udev_prop(dev.get(), "ID_VENDOR_ID");
        const QString pid = udev_prop(dev.get(), "ID_MODEL_ID");
        if (!vid.isEmpty() && !pid.isEmpty())
            usb.id = vid + ":" + pid;

        const QString spd = udev_attr(dev.get(), "speed");
        if (!spd.isEmpty())
            usb.speed = spd + " Mbps";

        devices.append(usb);
    }

    std::sort(devices.begin(), devices.end(), [](const HardwareInfo::UsbDevice &a, const HardwareInfo::UsbDevice &b) {
        return a.bus_device < b.bus_device;
    });
    return devices;
}

} // namespace

QString HardwareInfo::Gpu::short_label() const {
    if (name.isEmpty())
        return vendor;
    const QString lower = name.toLower();
    if (lower.contains("amd") || lower.contains("radeon") || lower.contains("ati")
        || lower.contains("nvidia") || lower.contains("geforce") || lower.contains("quadro")
        || lower.contains("intel") || lower.contains("virtio"))
        return name;
    if (vendor.contains("AMD", Qt::CaseInsensitive))
        return "AMD " + name;
    if (vendor.contains("NVIDIA", Qt::CaseInsensitive))
        return "NVIDIA " + name;
    if (vendor.contains("Intel", Qt::CaseInsensitive))
        return "Intel " + name;
    return name;
}

QString HardwareInfo::format_bytes(qint64 bytes) {
    if (bytes <= 0)
        return {};
    return QLocale().formattedDataSize(bytes, 1);
}

QString HardwareInfo::format_freq_khz(qint64 khz) {
    if (khz <= 0)
        return {};
    if (khz >= 1000000)
        return QString("%1 GHz").arg(khz / 1000000.0, 0, 'f', 2);
    return QString("%1 MHz").arg(khz / 1000);
}

HardwareInfo::Overview HardwareInfo::collect_overview() {
    Overview ov;
    ov.os_name = QSysInfo::prettyProductName();
    ov.kernel_version = QSysInfo::kernelVersion();
    ov.architecture = QSysInfo::currentCpuArchitecture();
    ov.hostname = QSysInfo::machineHostName();
    ov.cpu_model = proc_value("/proc/cpuinfo", "model name");
    if (ov.cpu_model.isEmpty())
        ov.cpu_model = proc_value("/proc/cpuinfo", "Hardware");

    qint64 mem_kb = proc_value("/proc/meminfo", "MemTotal").split(' ', Qt::SkipEmptyParts).value(0).toLongLong();
    ov.usable_memory_bytes = mem_kb > 0 ? mem_kb * 1024 : 0;

    UdevPtr u(udev_new(), udev_unref);
    for (const Gpu &gpu : collect_gpus(u.get())) {
        const QString label = gpu.short_label();
        if (!label.isEmpty())
            ov.graphics.append(label);
    }

    QStorageInfo root = QStorageInfo::root();
    const QString root_disk = resolve_root_disk_name(QString::fromUtf8(root.device()));
    if (!root_disk.isEmpty()) {
        qint64 sectors = read_trimmed("/sys/class/block/" + root_disk + "/size").toLongLong();
        if (sectors > 0)
            ov.root_disk_bytes = sectors * 512;
    }
    if (ov.root_disk_bytes <= 0 && root.isValid())
        ov.root_disk_bytes = root.bytesTotal();

    return ov;
}

HardwareInfo HardwareInfo::collect_full() {
    HardwareInfo info;
    info.os_name = QSysInfo::prettyProductName();
    info.kernel_version = QSysInfo::kernelVersion();
    info.hostname = QSysInfo::machineHostName();

    info.machine.vendor = clean_dmi(read_trimmed("/sys/class/dmi/id/sys_vendor"));
    info.machine.model = clean_dmi(read_trimmed("/sys/class/dmi/id/product_name"));
    info.machine.family = clean_dmi(read_trimmed("/sys/class/dmi/id/product_family"));
    info.machine.version = clean_dmi(read_trimmed("/sys/class/dmi/id/product_version"));
    info.machine.chassis = decode_chassis_type(read_trimmed("/sys/class/dmi/id/chassis_type"));

    info.board.vendor = clean_dmi(read_trimmed("/sys/class/dmi/id/board_vendor"));
    info.board.model = clean_dmi(read_trimmed("/sys/class/dmi/id/board_name"));
    info.board.version = clean_dmi(read_trimmed("/sys/class/dmi/id/board_version"));

    info.firmware = collect_firmware();
    info.cpu = collect_cpu();
    info.memory = collect_memory();

    QStorageInfo root = QStorageInfo::root();
    if (root.isValid()) {
        info.root_fs.total_bytes = root.bytesTotal();
        info.root_fs.available_bytes = root.bytesAvailable();
        info.root_fs.fs_type = QString::fromUtf8(root.fileSystemType());
        info.root_fs.device = QString::fromUtf8(root.device());
    }
    const QString root_disk = resolve_root_disk_name(info.root_fs.device);

    UdevPtr u(udev_new(), udev_unref);
    info.gpus = collect_gpus(u.get());
    info.disks = collect_disks(u.get(), root_disk);
    info.networks = collect_networks(u.get());
    info.audio_devices = collect_audio();
    info.pci_devices = collect_pci_devices(u.get());
    info.usb_devices = collect_usb_devices(u.get());

    return info;
}

QString HardwareInfo::to_plain_text(const QString &forest_version, bool redact) const {
    QString out;
    QTextStream s(&out);
    QHash<QString, QString> mac_tokens;
    auto redact_mac = [&](const QString &mac) -> QString {
        const QString norm = mac.toLower();
        if (norm.isEmpty() || norm == QLatin1String("00:00:00:00:00:00") || norm == QLatin1String("ff:ff:ff:ff:ff:ff"))
            return mac;
        auto it = mac_tokens.constFind(norm);
        if (it == mac_tokens.constEnd())
            it = mac_tokens.insert(norm, QStringLiteral("<mac-%1>").arg(mac_tokens.size() + 1));
        return *it;
    };
    auto redact_uuids = [](QString text) {
        static const QRegularExpression uuid_re(
            QStringLiteral("\\b[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\b"));
        return text.replace(uuid_re, QStringLiteral("<uuid>"));
    };

    auto section = [&](const QString &title) {
        if (!out.isEmpty())
            s << "\n";
        s << title << "\n";
    };
    auto row = [&](const QString &k, const QString &v) {
        if (!v.isEmpty())
            s << "  " << k << ": " << (redact ? redact_uuids(v) : v) << "\n";
    };

    section("System");
    row("Desktop", "Forest " + forest_version);
    row("OS", os_name);
    row("Kernel", kernel_version);
    row("Host Name", redact ? QStringLiteral("<host>") : hostname);

    if (!machine.vendor.isEmpty() || !machine.model.isEmpty() || !machine.chassis.isEmpty()) {
        section("Machine");
        row("Vendor", machine.vendor);
        row("Model", machine.model);
        row("Family", machine.family);
        row("Version", machine.version);
        row("Chassis", machine.chassis);
    }

    if (!board.vendor.isEmpty() || !board.model.isEmpty()) {
        section("Motherboard");
        row("Vendor", board.vendor);
        row("Model", board.model);
        row("Version", board.version);
    }

    section("Firmware");
    row("Vendor", firmware.vendor);
    row("Version", firmware.version);
    row("Release", firmware.release);
    row("Date", firmware.date);
    row("Boot Mode", firmware.boot_mode);
    row("Secure Boot", firmware.secure_boot);
    row("Secure Boot Mode", firmware.secure_boot_mode);

    section("Processor");
    row("Model", cpu.model);
    row("Architecture", cpu.architecture);
    if (cpu.physical_cores > 0 && cpu.logical_processors > 0)
        row("Cores / Threads", QString("%1 / %2").arg(cpu.physical_cores).arg(cpu.logical_processors));
    else if (cpu.logical_processors > 0)
        row("Logical Processors", QString::number(cpu.logical_processors));
    row("Max Frequency", format_freq_khz(cpu.max_freq_khz));
    row("Cache", cpu.cache);

    section("Memory");
    row("Usable Memory", format_bytes(memory.usable_bytes));
    if (memory.swap_bytes > 0)
        row("Swap", format_bytes(memory.swap_bytes));

    if (!gpus.isEmpty()) {
        section("Graphics");
        for (const Gpu &gpu : gpus) {
            QStringList parts;
            if (!gpu.name.isEmpty()) parts << gpu.name;
            if (!gpu.vendor.isEmpty()) parts << gpu.vendor;
            if (gpu.vram_bytes > 0) parts << ("VRAM " + format_bytes(gpu.vram_bytes));
            if (!gpu.driver.isEmpty()) parts << ("driver: " + gpu.driver);
            row(gpu.slot.isEmpty() ? "GPU" : gpu.slot, parts.join(" | "));
        }
    }

    if (root_fs.total_bytes > 0 || !disks.isEmpty()) {
        section("Storage");
        if (root_fs.total_bytes > 0) {
            QString desc = format_bytes(root_fs.total_bytes);
            if (root_fs.available_bytes > 0)
                desc += QString(" (%1 free)").arg(format_bytes(root_fs.available_bytes));
            if (!root_fs.fs_type.isEmpty())
                desc += " [" + root_fs.fs_type + "]";
            row("Root Filesystem", desc);
        }
        for (const Disk &d : disks) {
            QStringList parts;
            parts << format_bytes(d.size_bytes);
            if (!d.transport.isEmpty()) parts << d.transport;
            if (!d.media_type.isEmpty()) parts << d.media_type;
            if (d.is_root) parts << "Root";
            row(d.model + " (" + d.device + ")", parts.join(", "));
        }
    }

    if (!networks.isEmpty()) {
        section("Network");
        for (const Network &n : networks) {
            QStringList parts;
            parts << n.type;
            if (!n.model.isEmpty()) parts << n.model;
            if (!n.driver.isEmpty()) parts << ("driver: " + n.driver);
            if (!n.mac.isEmpty()) parts << (redact ? redact_mac(n.mac) : n.mac);
            if (!n.state.isEmpty()) parts << n.state;
            if (n.speed_mbps > 0) parts << QString("%1 Mbps").arg(n.speed_mbps);
            row(n.interface_name, parts.join(" | "));
        }
    }

    if (!audio_devices.isEmpty()) {
        section("Audio");
        for (const Audio &a : audio_devices)
            row(a.name, a.detail.isEmpty() ? a.name : a.detail);
    }

    return out;
}
