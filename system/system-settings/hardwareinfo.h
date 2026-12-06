// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef HARDWAREINFO_H
#define HARDWAREINFO_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QtGlobal>

struct HardwareInfo {
    struct Machine {
        QString vendor;
        QString model;
        QString family;
        QString version;
        QString chassis;
    };

    struct Board {
        QString vendor;
        QString model;
        QString version;
    };

    struct Firmware {
        QString vendor;
        QString version;
        QString release;
        QString date;
        QString boot_mode;
        QString secure_boot;
        QString secure_boot_mode;
    };

    struct Cpu {
        QString model;
        QString architecture;
        int physical_cores = 0;
        int logical_processors = 0;
        qint64 max_freq_khz = 0;
        QString cache;
    };

    struct Memory {
        qint64 usable_bytes = 0;
        qint64 swap_bytes = 0;
    };

    struct Gpu {
        QString name;
        QString vendor;
        QString driver;
        QString slot;
        qint64 vram_bytes = 0;
        bool boot_vga = false;

        QString short_label() const;
    };

    struct RootFilesystem {
        qint64 total_bytes = 0;
        qint64 available_bytes = 0;
        QString fs_type;
        QString device;
    };

    struct Disk {
        QString device;
        QString model;
        qint64 size_bytes = 0;
        QString transport;
        QString media_type;
        bool is_root = false;
    };

    struct Network {
        QString interface_name;
        QString type;
        QString model;
        QString vendor;
        QString driver;
        QString mac;
        QString state;
        int speed_mbps = 0;
    };

    struct Audio {
        QString name;
        QString driver;
        QString detail;
    };

    struct PciDevice {
        QString slot;
        QString class_name;
        QString vendor;
        QString model;
        QString driver;
        QString id;
    };

    struct UsbDevice {
        QString bus_device;
        QString vendor;
        QString model;
        QString id;
        QString speed;
    };

    struct Overview {
        QString os_name;
        QString kernel_version;
        QString cpu_model;
        QString architecture;
        qint64 usable_memory_bytes = 0;
        QString hostname;
        QStringList graphics;
        qint64 root_disk_bytes = 0;
    };

    QString os_name;
    QString kernel_version;
    QString hostname;
    Machine machine;
    Board board;
    Firmware firmware;
    Cpu cpu;
    Memory memory;
    QList<Gpu> gpus;
    RootFilesystem root_fs;
    QList<Disk> disks;
    QList<Network> networks;
    QList<Audio> audio_devices;
    QList<PciDevice> pci_devices;
    QList<UsbDevice> usb_devices;

    static Overview collect_overview();
    static HardwareInfo collect_full();
    static QString format_bytes(qint64 bytes);
    static QString format_freq_khz(qint64 khz);

    QString to_plain_text(const QString &forest_version, bool redact = false) const;
};

#endif // HARDWAREINFO_H
