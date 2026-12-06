// SPDX-License-Identifier: LGPL-3.0-or-later

#include "hardwarepage.h"
#include "diagnosticreport.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QLabel *make_value_label(const QString &text) {
    QLabel *label = new QLabel(text);
    label->setObjectName("settingsInfoLabel");
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return label;
}

QString short_pci_slot(const QString &slot) {
    return slot.startsWith("0000:") ? slot.mid(5) : slot;
}

} // namespace

HardwarePage::HardwarePage() {
    settings_item = new settings_page("system/hardware", "Hardware", "cpu", 10);
    settings_item->set_keywords({
        "system", "info", "machine", "computer", "vendor", "model",
        "motherboard", "board", "bios", "uefi", "firmware", "boot", "secure boot",
        "cpu", "processor", "cores", "threads", "frequency", "cache",
        "memory", "ram", "swap", "gpu", "graphics", "video", "vram", "driver",
        "storage", "disk", "drive", "ssd", "hdd", "nvme", "filesystem",
        "network", "ethernet", "wifi", "mac", "audio", "sound", "pci", "usb", "devices",
        "report", "diagnostic"
    });
    connect(settings_item, &settings_category::opened, this, [this] {
        if (settings_item->child_items().isEmpty())
            load_hardware();
    });
}

void HardwarePage::add_info_row(settings_widget_group *group, const QString &name,
                                const QString &value, const QString &description) {
    if (value.isEmpty() && description.isEmpty())
        return;
    group->add_child(new settings_widget(name, description, make_value_label(value)));
}

QWidget *HardwarePage::make_device_panel(const QString &placeholder,
                                         const QStringList &headers,
                                         const QList<QStringList> &rows,
                                         const QStringList &details,
                                         const QStringList &search_blobs) {
    QWidget *panel = new QWidget;
    panel->setObjectName("hardwareDevicePanel");
    QVBoxLayout *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    QLineEdit *filter = new QLineEdit;
    filter->setObjectName("hardwareFilter");
    filter->setPlaceholderText(placeholder);
    filter->setClearButtonEnabled(true);
    layout->addWidget(filter);

    QTreeWidget *tree = new QTreeWidget;
    tree->setObjectName("hardwareDeviceTree");
    tree->setColumnCount(headers.size());
    tree->setHeaderLabels(headers);
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->setEditTriggers(QAbstractItemView::NoEditTriggers);

    QHeaderView *hdr = tree->header();
    hdr->setStretchLastSection(false);
    for (int col = 0; col < headers.size(); ++col) {
        hdr->setSectionResizeMode(col, col == 1 ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    }

    for (int i = 0; i < rows.size(); ++i) {
        QTreeWidgetItem *item = new QTreeWidgetItem(rows[i]);
        item->setData(0, Qt::UserRole, details.value(i));
        item->setData(0, Qt::UserRole + 1, search_blobs.value(i).toLower());
        for (int col = 0; col < rows[i].size(); ++col)
            item->setToolTip(col, details.value(i));
        tree->addTopLevelItem(item);
    }

    int target_height = std::clamp(32 + static_cast<int>(rows.size()) * 26, 120, 260);
    tree->setFixedHeight(target_height);
    layout->addWidget(tree);

    QLabel *detail_label = new QLabel("Select a device to view details.");
    detail_label->setObjectName("hardwareDeviceDetail");
    detail_label->setWordWrap(true);
    detail_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(detail_label);

    connect(tree, &QTreeWidget::currentItemChanged, detail_label, [detail_label](QTreeWidgetItem *cur) {
        if (!cur) {
            detail_label->setText("Select a device to view details.");
            return;
        }
        detail_label->setText(cur->data(0, Qt::UserRole).toString());
    });

    connect(filter, &QLineEdit::textChanged, tree, [tree](const QString &text) {
        const QStringList words = text.toLower().split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *item = tree->topLevelItem(i);
            const QString blob = item->data(0, Qt::UserRole + 1).toString();
            bool match = true;
            for (const QString &w : words) {
                if (!blob.contains(w)) {
                    match = false;
                    break;
                }
            }
            item->setHidden(!match);
        }
    });

    panel->hide();
    return panel;
}

void HardwarePage::load_hardware() {
    current_info = HardwareInfo::collect_full();
    const HardwareInfo &info = current_info;

    // Action bar: refresh.
    QWidget *toolbar = new QWidget;
    toolbar->setObjectName("hardwareToolbar");
    QHBoxLayout *tb_layout = new QHBoxLayout(toolbar);
    tb_layout->setContentsMargins(0, 0, 0, 0);
    tb_layout->setSpacing(8);
    tb_layout->addStretch(1);

    QPushButton *refresh_btn = new QPushButton(QIcon::fromTheme("view-refresh"), "Refresh");
    connect(refresh_btn, &QPushButton::clicked, this, &HardwarePage::reload_hardware);
    tb_layout->addWidget(refresh_btn);
    settings_item->add_child(new settings_widget("", "", toolbar, true));

    // Machine
    if (!info.machine.vendor.isEmpty() || !info.machine.model.isEmpty()
        || !info.machine.family.isEmpty() || !info.machine.version.isEmpty()
        || !info.machine.chassis.isEmpty()) {
        settings_widget_group *g = new settings_widget_group("Machine");
        settings_item->add_child(g);
        add_info_row(g, "Vendor", info.machine.vendor);
        add_info_row(g, "Model", info.machine.model);
        add_info_row(g, "Family", info.machine.family);
        add_info_row(g, "Version", info.machine.version);
        add_info_row(g, "Chassis", info.machine.chassis);
    }

    // Motherboard
    if (!info.board.vendor.isEmpty() || !info.board.model.isEmpty() || !info.board.version.isEmpty()) {
        settings_widget_group *g = new settings_widget_group("Motherboard");
        settings_item->add_child(g);
        add_info_row(g, "Vendor", info.board.vendor);
        add_info_row(g, "Model", info.board.model);
        add_info_row(g, "Version", info.board.version);
    }

    // Firmware / BIOS & Boot
    {
        settings_widget_group *g = new settings_widget_group("Firmware");
        settings_item->add_child(g);
        add_info_row(g, "BIOS Vendor", info.firmware.vendor);
        add_info_row(g, "BIOS Version", info.firmware.version);
        add_info_row(g, "BIOS Release", info.firmware.release);
        add_info_row(g, "Release Date", info.firmware.date);
        add_info_row(g, "Boot Mode", info.firmware.boot_mode);
        add_info_row(g, "Secure Boot", info.firmware.secure_boot);
        add_info_row(g, "Secure Boot Mode", info.firmware.secure_boot_mode);
    }

    // Processor
    {
        settings_widget_group *g = new settings_widget_group("Processor");
        settings_item->add_child(g);
        add_info_row(g, "Model", info.cpu.model);
        add_info_row(g, "Architecture", info.cpu.architecture);
        if (info.cpu.physical_cores > 0 && info.cpu.logical_processors > 0) {
            add_info_row(g, "Cores / Threads",
                         QString("%1 cores / %2 threads").arg(info.cpu.physical_cores).arg(info.cpu.logical_processors));
        } else if (info.cpu.logical_processors > 0) {
            add_info_row(g, "Logical Processors", QString::number(info.cpu.logical_processors));
        }
        add_info_row(g, "Max Frequency", HardwareInfo::format_freq_khz(info.cpu.max_freq_khz));
        add_info_row(g, "Cache", info.cpu.cache);
    }

    // Memory
    {
        settings_widget_group *g = new settings_widget_group("Memory");
        settings_item->add_child(g);
        add_info_row(g, "Usable Memory", HardwareInfo::format_bytes(info.memory.usable_bytes));
        if (info.memory.swap_bytes > 0)
            add_info_row(g, "Swap", HardwareInfo::format_bytes(info.memory.swap_bytes));
    }

    // Graphics
    for (int i = 0; i < info.gpus.size(); ++i) {
        const HardwareInfo::Gpu &gpu = info.gpus[i];
        const QString title = info.gpus.size() == 1 ? "Graphics" : QString("Graphics (%1)").arg(i + 1);
        settings_widget_group *g = new settings_widget_group(title);
        settings_item->add_child(g);
        add_info_row(g, "Model", gpu.name);
        add_info_row(g, "Vendor", gpu.vendor);
        if (gpu.vram_bytes > 0)
            add_info_row(g, "VRAM", HardwareInfo::format_bytes(gpu.vram_bytes));
        add_info_row(g, "Driver", gpu.driver);
        add_info_row(g, "PCI Slot", short_pci_slot(gpu.slot));
    }

    // Storage
    if (info.root_fs.total_bytes > 0 || !info.disks.isEmpty()) {
        settings_widget_group *g = new settings_widget_group("Storage");
        settings_item->add_child(g);
        if (info.root_fs.total_bytes > 0) {
            QString val = HardwareInfo::format_bytes(info.root_fs.total_bytes);
            if (info.root_fs.available_bytes > 0)
                val += QString(" (%1 free)").arg(HardwareInfo::format_bytes(info.root_fs.available_bytes));
            QStringList desc;
            if (!info.root_fs.device.isEmpty()) desc << info.root_fs.device;
            if (!info.root_fs.fs_type.isEmpty()) desc << info.root_fs.fs_type;
            add_info_row(g, "Root Filesystem", val, desc.join(" · "));
        }
        for (const HardwareInfo::Disk &disk : info.disks) {
            QStringList desc;
            desc << ("/dev/" + disk.device);
            QStringList kind;
            if (!disk.transport.isEmpty()) kind << disk.transport;
            if (!disk.media_type.isEmpty()) kind << disk.media_type;
            if (!kind.isEmpty()) desc << kind.join(' ');
            if (disk.is_root) desc << "Root disk";
            add_info_row(g, disk.model, HardwareInfo::format_bytes(disk.size_bytes), desc.join(" · "));
        }
    }

    // Network
    if (!info.networks.isEmpty()) {
        settings_widget_group *g = new settings_widget_group("Network");
        settings_item->add_child(g);
        for (const HardwareInfo::Network &net : info.networks) {
            const QString title = QString("%1 (%2)").arg(net.type, net.interface_name);
            QStringList desc;
            if (!net.model.isEmpty()) desc << net.model;
            if (!net.driver.isEmpty()) desc << net.driver;
            if (!net.mac.isEmpty()) desc << net.mac;
            QString status = net.state;
            if (!status.isEmpty())
                status[0] = status[0].toUpper();
            if (net.speed_mbps > 0)
                status += QString(" (%1 Mbps)").arg(net.speed_mbps);
            add_info_row(g, title, status, desc.join(" · "));
        }
    }

    // Audio
    if (!info.audio_devices.isEmpty()) {
        settings_widget_group *g = new settings_widget_group("Audio");
        settings_item->add_child(g);
        for (const HardwareInfo::Audio &audio : info.audio_devices) {
            QString desc = (audio.detail != audio.name) ? audio.detail : QString();
            add_info_row(g, audio.name, audio.driver, desc);
        }
    }

    // Connected Devices (collapsible PCI & USB lists)
    if (!info.pci_devices.isEmpty() || !info.usb_devices.isEmpty()) {
        settings_widget_group *g = new settings_widget_group("Connected Devices");
        settings_item->add_child(g);

        if (!info.pci_devices.isEmpty()) {
            QList<QStringList> rows;
            QStringList details;
            QStringList blobs;
            for (const HardwareInfo::PciDevice &p : info.pci_devices) {
                const QString slot = short_pci_slot(p.slot);
                QString label = p.model;
                if (label.isEmpty())
                    label = !p.class_name.isEmpty() ? p.class_name : p.id;
                else if (!p.class_name.isEmpty())
                    label = p.class_name + " — " + label;

                rows.append({slot, label, p.driver});

                QStringList d;
                if (!p.slot.isEmpty()) d << ("Slot: " + p.slot);
                if (!p.class_name.isEmpty()) d << ("Class: " + p.class_name);
                if (!p.vendor.isEmpty()) d << ("Vendor: " + p.vendor);
                if (!p.model.isEmpty()) d << ("Model: " + p.model);
                if (!p.id.isEmpty()) d << ("ID: " + p.id);
                if (!p.driver.isEmpty()) d << ("Driver: " + p.driver);
                const QString detail = d.join("  ·  ");
                details.append(detail);
                blobs.append(slot + ' ' + label + ' ' + detail);
            }

            QWidget *pci_panel = make_device_panel(
                "Filter PCI devices...",
                {"Slot", "Device", "Driver"},
                rows, details, blobs);

            QPushButton *pci_toggle = new QPushButton("Show");
            pci_toggle->setCheckable(true);
            connect(pci_toggle, &QPushButton::toggled, pci_panel, [pci_toggle, pci_panel](bool checked) {
                pci_toggle->setText(checked ? "Hide" : "Show");
                pci_panel->setVisible(checked);
            });
            g->add_child(new settings_widget(
                "PCI Devices",
                QString("%1 devices").arg(info.pci_devices.size()),
                pci_toggle));
            g->add_child(new settings_widget("", "", pci_panel));
        }

        if (!info.usb_devices.isEmpty()) {
            QList<QStringList> rows;
            QStringList details;
            QStringList blobs;
            for (const HardwareInfo::UsbDevice &u : info.usb_devices) {
                QString label = u.model;
                if (label.isEmpty())
                    label = !u.vendor.isEmpty() ? u.vendor : u.id;
                else if (!u.vendor.isEmpty() && !label.contains(u.vendor, Qt::CaseInsensitive))
                    label = u.vendor + " — " + label;

                rows.append({u.id, label, u.speed});

                QStringList d;
                if (!u.bus_device.isEmpty()) d << u.bus_device;
                if (!u.vendor.isEmpty()) d << ("Vendor: " + u.vendor);
                if (!u.model.isEmpty()) d << ("Model: " + u.model);
                if (!u.id.isEmpty()) d << ("ID: " + u.id);
                if (!u.speed.isEmpty()) d << ("Speed: " + u.speed);
                const QString detail = d.join("  ·  ");
                details.append(detail);
                blobs.append(u.id + ' ' + label + ' ' + detail);
            }

            QWidget *usb_panel = make_device_panel(
                "Filter USB devices...",
                {"ID", "Device", "Speed"},
                rows, details, blobs);

            QPushButton *usb_toggle = new QPushButton("Show");
            usb_toggle->setCheckable(true);
            connect(usb_toggle, &QPushButton::toggled, usb_panel, [usb_toggle, usb_panel](bool checked) {
                usb_toggle->setText(checked ? "Hide" : "Show");
                usb_panel->setVisible(checked);
            });
            g->add_child(new settings_widget(
                "USB Devices",
                QString("%1 devices").arg(info.usb_devices.size()),
                usb_toggle));
            g->add_child(new settings_widget("", "", usb_panel));
        }
    }

    // Reports
    {
        settings_widget_group *g = new settings_widget_group("Reports");
        settings_item->add_child(g);

        auto make_copy_btn = [this](const QString &label, bool redact) {
            QPushButton *btn = new QPushButton(QIcon::fromTheme("edit-copy"), label);
            connect(btn, &QPushButton::clicked, btn, [this, btn, label, redact] {
                if (QClipboard *cb = QGuiApplication::clipboard())
                    cb->setText(current_info.to_plain_text(FOREST_VERSION, redact));
                btn->setText("Copied");
                QPointer<QPushButton> safe_btn(btn);
                QTimer::singleShot(1500, btn, [safe_btn, label] {
                    if (safe_btn)
                        safe_btn->setText(label);
                });
            });
            return btn;
        };

        QWidget *copy_buttons = new QWidget;
        QHBoxLayout *copy_layout = new QHBoxLayout(copy_buttons);
        copy_layout->setContentsMargins(0, 0, 0, 0);
        copy_layout->setSpacing(6);
        copy_layout->addWidget(make_copy_btn("Copy Redacted", true));
        copy_layout->addWidget(make_copy_btn("Copy Full", false));

        g->add_child(new settings_widget(
            "Hardware Report",
            "Redacted omits host name, MAC addresses, and UUIDs",
            copy_buttons));

        QPushButton *bundle_btn = new QPushButton(QIcon::fromTheme("document-save"), "Save Bundle...");
        connect(bundle_btn, &QPushButton::clicked, bundle_btn, [bundle_btn] {
            diagnosticreport::saveBundle(bundle_btn->window(), bundle_btn);
        });
        g->add_child(new settings_widget(
            "Diagnostic Bundle",
            "Collect redacted Forest and Biome logs, configs, and system details into a zip archive",
            bundle_btn));
    }
}

void HardwarePage::reload_hardware() {
    settings_item->clear();
    load_hardware();
    settings_item->notify_updated();
}
