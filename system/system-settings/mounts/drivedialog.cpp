// SPDX-License-Identifier: LGPL-3.0-or-later

#include "drivedialog.h"
#include "mountsconfig.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

DriveDialog::DriveDialog(const mounts::MountItem &item, bool remountAtLogin,
                         bool supportsRemount, QWidget *parent)
    : QDialog(parent),
      m_initialMountPoint(item.configuredMountPoint),
      m_initialRemount(remountAtLogin),
      m_canEditMountPoint(item.canEditMountPoint) {
    setWindowTitle(tr("Drive Settings"));
    setWindowIcon(QIcon::fromTheme(item.icon.isEmpty() ? QStringLiteral("drive-harddisk") : item.icon));
    setMinimumWidth(440);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *infoForm = new QFormLayout;
    infoForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    auto *nameLbl = new QLabel(item.name, this);
    infoForm->addRow(tr("Drive:"), nameLbl);

    if (!item.uuid.isEmpty()) {
        auto *uuidLbl = new QLabel(item.uuid, this);
        uuidLbl->setObjectName(QStringLiteral("settingsRowDescription"));
        uuidLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        infoForm->addRow(tr("UUID:"), uuidLbl);
    }

    QString statusText;
    if (item.mounted)
        statusText = item.mountPath.isEmpty() ? tr("Mounted") : tr("Mounted at %1").arg(item.mountPath);
    else if (item.kind == QLatin1String("encrypted"))
        statusText = tr("Locked");
    else
        statusText = tr("Not mounted");
    auto *statusLbl = new QLabel(statusText, this);
    statusLbl->setObjectName(QStringLiteral("settingsRowDescription"));
    statusLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    infoForm->addRow(tr("Status:"), statusLbl);

    root->addLayout(infoForm);

    m_customPathCheck = new QCheckBox(tr("Use custom mount point"), this);
    m_customPathCheck->setChecked(!m_initialMountPoint.isEmpty());
    m_customPathCheck->setEnabled(m_canEditMountPoint);
    root->addWidget(m_customPathCheck);

    auto *pathRow = new QHBoxLayout;
    pathRow->setContentsMargins(0, 0, 0, 0);
    pathRow->setSpacing(6);

    m_pathEdit = new QLineEdit(m_initialMountPoint, this);
    m_pathEdit->setPlaceholderText(tr("/mnt/drive"));
    pathRow->addWidget(m_pathEdit, 1);

    m_browseBtn = new QPushButton(tr("Browse…"), this);
    connect(m_browseBtn, &QPushButton::clicked, this, &DriveDialog::onBrowse);
    pathRow->addWidget(m_browseBtn);
    root->addLayout(pathRow);

    m_pathErrorLabel = new QLabel(this);
    m_pathErrorLabel->setObjectName(QStringLiteral("displaysErrorLabel"));
    m_pathErrorLabel->setWordWrap(true);
    m_pathErrorLabel->hide();
    root->addWidget(m_pathErrorLabel);

    m_pathWarningLabel = new QLabel(this);
    m_pathWarningLabel->setObjectName(QStringLiteral("settingsNoteLabel"));
    m_pathWarningLabel->setWordWrap(true);
    m_pathWarningLabel->hide();
    root->addWidget(m_pathWarningLabel);

    QString mountNote;
    if (!m_canEditMountPoint) {
        mountNote = item.kind == QLatin1String("encrypted")
            ? tr("Unlock this drive first to configure a custom mount point.")
            : tr("Custom mount points are not supported for this device.");
    } else if (item.mounted) {
        mountNote = tr("Updates /etc/fstab via UDisks2 (requires administrator permission) and takes effect on the next mount.");
    } else {
        mountNote = tr("Updates /etc/fstab via UDisks2 (requires administrator permission).");
    }
    auto *noteLabel = new QLabel(mountNote, this);
    noteLabel->setObjectName(QStringLiteral("settingsNoteLabel"));
    noteLabel->setWordWrap(true);
    root->addWidget(noteLabel);

    m_loginCheck = new QCheckBox(tr("Mount automatically at login"), this);
    m_loginCheck->setChecked(remountAtLogin);
    m_loginCheck->setEnabled(supportsRemount);
    root->addWidget(m_loginCheck);

    if (!item.removable && supportsRemount) {
        auto *loginNoteLabel = new QLabel(
            m_canEditMountPoint
                ? tr("Internal drives require an administrator password to mount at login unless a custom mount point is configured.")
                : tr("Internal drives require an administrator password to mount at login."),
            this);
        loginNoteLabel->setObjectName(QStringLiteral("settingsNoteLabel"));
        loginNoteLabel->setWordWrap(true);
        root->addWidget(loginNoteLabel);
    }

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(m_buttons);

    connect(m_customPathCheck, &QCheckBox::toggled, this, &DriveDialog::updateState);
    connect(m_pathEdit, &QLineEdit::textChanged, this, &DriveDialog::updateState);

    updateState();
}

bool DriveDialog::mountAtLogin() const {
    return m_loginCheck->isChecked();
}

QString DriveDialog::customMountPoint() const {
    if (!m_canEditMountPoint || !m_customPathCheck->isChecked())
        return QString();
    return m_normalizedPath;
}

bool DriveDialog::mountPointChanged() const {
    return m_canEditMountPoint && (customMountPoint() != m_initialMountPoint);
}

bool DriveDialog::remountChanged() const {
    return m_loginCheck->isEnabled() && (m_loginCheck->isChecked() != m_initialRemount);
}

void DriveDialog::onBrowse() {
    QString startDir = m_pathEdit->text().trimmed();
    if (startDir.isEmpty() || !QDir(startDir).exists())
        startDir = QDir(QStringLiteral("/mnt")).exists() ? QStringLiteral("/mnt") : QStringLiteral("/");
    const QString chosen = QFileDialog::getExistingDirectory(
        this, tr("Select Mount Point"), startDir, QFileDialog::ShowDirsOnly);
    if (!chosen.isEmpty())
        m_pathEdit->setText(chosen);
}

void DriveDialog::updateState() {
    const bool useCustom = m_canEditMountPoint && m_customPathCheck->isChecked();
    m_pathEdit->setEnabled(useCustom);
    m_browseBtn->setEnabled(useCustom);

    bool valid = true;
    m_normalizedPath.clear();
    m_pathErrorLabel->hide();
    m_pathWarningLabel->hide();

    if (useCustom) {
        const QString raw = m_pathEdit->text().trimmed();
        if (raw.isEmpty()) {
            valid = false;
        } else {
            QString err;
            m_normalizedPath = mounts::normalizeMountPoint(raw, &err);
            if (m_normalizedPath.isEmpty()) {
                valid = false;
                m_pathErrorLabel->setText(err);
                m_pathErrorLabel->show();
            } else {
                const QFileInfo info(m_normalizedPath);
                if (!info.exists()) {
                    if (info.isSymLink()) {
                        valid = false;
                        m_pathErrorLabel->setText(
                            tr("\"%1\" is a broken symbolic link.").arg(m_normalizedPath));
                        m_pathErrorLabel->show();
                    } else {
                        m_pathWarningLabel->setText(
                            tr("\"%1\" does not exist yet. Create this directory before mounting.")
                                .arg(m_normalizedPath));
                        m_pathWarningLabel->show();
                    }
                } else if (!info.isDir()) {
                    valid = false;
                    m_pathErrorLabel->setText(
                        tr("\"%1\" exists and is not a directory.").arg(m_normalizedPath));
                    m_pathErrorLabel->show();
                }
            }
        }
    }

    if (QPushButton *saveBtn = m_buttons->button(QDialogButtonBox::Save))
        saveBtn->setEnabled(valid);
}
