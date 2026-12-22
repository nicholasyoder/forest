// SPDX-License-Identifier: LGPL-3.0-or-later

#include "aboutpage.h"
#include "diagnosticreport.h"
#include "hardwareinfo.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

// Not a QLabel pixmap, so it's rendered for whichever screen it's on.
class LogoWidget : public QWidget
{
public:
    LogoWidget() { setFixedSize(100, 100); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        m_icon.paint(&painter, rect());
    }

private:
    QIcon m_icon = QIcon::fromTheme(QStringLiteral("org.forest.Forest"));
};

} // namespace

AboutPage::AboutPage(){
    settings_item = new settings_page("system/about");
    connect(settings_item, &settings_category::opened, this, &AboutPage::load_about_data);

    QFrame *logo_base = new QFrame;
    QHBoxLayout *logo_h_layout = new QHBoxLayout(logo_base);
    logo_h_layout->setContentsMargins(QMargins(10,10,10,10));
    logo_h_layout->setSpacing(0);
    logo_h_layout->addStretch(1);
    QVBoxLayout *logo_v_layout = new QVBoxLayout;
    logo_v_layout->setContentsMargins(QMargins(0,0,0,0));
    logo_v_layout->setSpacing(5);
    QHBoxLayout *logo_center_layout = new QHBoxLayout;
    logo_center_layout->setContentsMargins(QMargins(0,0,0,0));
    logo_center_layout->setSpacing(0);
    logo_center_layout->addStretch(1);
    logo_center_layout->addWidget(new LogoWidget);
    logo_center_layout->addStretch(1);
    logo_v_layout->addLayout(logo_center_layout);
    logo_label = new QLabel("Forest 0.0.0");
    QFont f;
    f.setPointSize(26);
    logo_label->setFont(f);
    logo_v_layout->addWidget(logo_label);
    logo_h_layout->addLayout(logo_v_layout);
    logo_h_layout->addStretch(1);
    settings_item->add_child(new settings_widget("", "", logo_base, true));

    settings_widget_group *info_wg = new settings_widget_group;
    settings_item->add_child(info_wg);

    os_name_label = make_info_label();
    info_wg->add_child(new settings_widget("OS Name", "", os_name_label));
    kernel_version_label = make_info_label();
    info_wg->add_child(new settings_widget("Kernel Version", "", kernel_version_label));
    cpu_model_label = make_info_label();
    info_wg->add_child(new settings_widget("CPU Model", "", cpu_model_label));
    architecture_label = make_info_label();
    info_wg->add_child(new settings_widget("Architecture", "", architecture_label));
    memory_label = make_info_label();
    info_wg->add_child(new settings_widget("Usable Memory", "", memory_label));
    graphics_label = make_info_label();
    info_wg->add_child(new settings_widget("Graphics", "", graphics_label));
    storage_label = make_info_label();
    info_wg->add_child(new settings_widget("Disk Capacity", "", storage_label));
    hostname_label = make_info_label();
    info_wg->add_child(new settings_widget("Host Name", "", hostname_label));

    settings_widget_group *more_wg = new settings_widget_group;
    settings_item->add_child(more_wg);
    QPushButton *details_btn = new QPushButton("Hardware Details");
    connect(details_btn, &QPushButton::clicked, settings_item, [this]{
        emit settings_item->open_requested("system/hardware");
    });
    more_wg->add_child(new settings_widget(
        "More Hardware Information",
        "Machine, motherboard, firmware, storage drives, network, and connected devices",
        details_btn));

    QPushButton *report_btn = new QPushButton("Save Report...");
    connect(report_btn, &QPushButton::clicked, report_btn, [report_btn]{
        diagnosticreport::saveBundle(report_btn->window(), report_btn);
    });
    more_wg->add_child(new settings_widget(
        "Diagnostic Report",
        "Collect redacted Forest and Biome logs, configs, and system details into a zip archive",
        report_btn));
}

QLabel *AboutPage::make_info_label(){
    QLabel *label = new QLabel;
    label->setObjectName("settingsInfoLabel");
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return label;
}

void AboutPage::load_about_data(){
    logo_label->setText("Forest " FOREST_VERSION);

    const HardwareInfo::Overview ov = HardwareInfo::collect_overview();
    os_name_label->setText(ov.os_name);
    kernel_version_label->setText(ov.kernel_version);
    cpu_model_label->setText(ov.cpu_model);
    architecture_label->setText(ov.architecture);
    memory_label->setText(HardwareInfo::format_bytes(ov.usable_memory_bytes));
    hostname_label->setText(ov.hostname);

    const QString gpu_text = ov.graphics.join('\n');
    graphics_label->setText(gpu_text);
    graphics_label->setVisible(!gpu_text.isEmpty());

    const QString disk_text = HardwareInfo::format_bytes(ov.root_disk_bytes);
    storage_label->setText(disk_text);
    storage_label->setVisible(!disk_text.isEmpty());
}
