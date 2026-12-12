// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sharedialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

ShareDialog::ShareDialog(const mounts::SavedShare &initial, bool editing,
                         const QStringList &usedSshfsMountPoints, QWidget *parent)
    : QDialog(parent), m_usedSshfsMountPoints(usedSshfsMountPoints) {
    initUi(editing, initial.name, initial.mountAtLogin);

    if (!initial.uri.isEmpty())
        populateFromUri(initial.uri);

    updateProtocolUi();
    updatePreview();

    if (m_serverEdit->text().isEmpty())
        m_serverEdit->setFocus();
    else
        m_nameEdit->setFocus();
}

ShareDialog::ShareDialog(const mounts::SavedSshfs &initial, bool editing,
                         const QStringList &usedSshfsMountPoints, QWidget *parent)
    : QDialog(parent), m_usedSshfsMountPoints(usedSshfsMountPoints) {
    initUi(editing, initial.name, initial.mountAtLogin);
    populateFromSshfs(initial);

    updateProtocolUi();
    updatePreview();

    if (m_serverEdit->text().isEmpty())
        m_serverEdit->setFocus();
    else if (m_mountPointEdit->text().isEmpty())
        m_mountPointEdit->setFocus();
    else
        m_nameEdit->setFocus();
}

void ShareDialog::initUi(bool editing, const QString &initialName, bool initialLogin) {
    setWindowTitle(editing ? tr("Edit Network Share") : tr("Add Network Share"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("folder-remote")));
    setMinimumWidth(460);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    m_form = new QFormLayout;
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_nameEdit = new QLineEdit(initialName, this);
    m_nameEdit->setPlaceholderText(tr("Optional (derived from address)"));
    m_form->addRow(tr("Name:"), m_nameEdit);

    m_protocolCombo = new QComboBox(this);
    m_protocolCombo->addItem(tr("SMB (Windows Share)"), QStringLiteral("smb"));
    m_protocolCombo->addItem(tr("SFTP (SSH / GVfs)"), QStringLiteral("sftp"));
    m_protocolCombo->addItem(tr("SSHFS (Local Mount)"), QStringLiteral("sshfs"));
    m_protocolCombo->addItem(tr("WebDAV (HTTPS)"), QStringLiteral("davs"));
    m_protocolCombo->addItem(tr("WebDAV (HTTP)"), QStringLiteral("dav"));
    m_protocolCombo->addItem(tr("FTP"), QStringLiteral("ftp"));
    m_protocolCombo->addItem(tr("FTPS"), QStringLiteral("ftps"));
    m_protocolCombo->addItem(tr("NFS"), QStringLiteral("nfs"));
    m_form->addRow(tr("Protocol:"), m_protocolCombo);

    m_serverEdit = new QLineEdit(this);
    m_form->addRow(tr("Server:"), m_serverEdit);

    m_portSpin = new QSpinBox(this);
    m_portSpin->setRange(0, 65535);
    m_portSpin->setSpecialValueText(tr("Default"));
    m_portSpin->setValue(0);
    m_form->addRow(tr("Port:"), m_portSpin);

    m_pathEdit = new QLineEdit(this);
    m_form->addRow(tr("Share / Path:"), m_pathEdit);

    m_userEdit = new QLineEdit(this);
    m_form->addRow(tr("Username:"), m_userEdit);

    m_mountPointRow = new QWidget(this);
    auto *mpLayout = new QHBoxLayout(m_mountPointRow);
    mpLayout->setContentsMargins(0, 0, 0, 0);
    mpLayout->setSpacing(6);
    m_mountPointEdit = new QLineEdit(m_mountPointRow);
    m_mountPointEdit->setPlaceholderText(tr("~/Mounts/server"));
    mpLayout->addWidget(m_mountPointEdit, 1);
    m_browseBtn = new QPushButton(tr("Browse…"), m_mountPointRow);
    connect(m_browseBtn, &QPushButton::clicked, this, &ShareDialog::onBrowseMountPoint);
    mpLayout->addWidget(m_browseBtn);
    m_form->addRow(tr("Mount point:"), m_mountPointRow);

    root->addLayout(m_form);

    m_loginCheck = new QCheckBox(this);
    m_loginCheck->setChecked(initialLogin);
    root->addWidget(m_loginCheck);

    m_previewLabel = new QLabel(this);
    m_previewLabel->setWordWrap(true);
    m_previewLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(m_previewLabel);

    m_noteLabel = new QLabel(this);
    m_noteLabel->setObjectName(QStringLiteral("settingsNoteLabel"));
    m_noteLabel->setWordWrap(true);
    root->addWidget(m_noteLabel);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(m_buttons);

    connect(m_protocolCombo, &QComboBox::currentIndexChanged, this, [this] {
        updateProtocolUi();
        updatePreview();
        adjustSize();
    });
    connect(m_serverEdit, &QLineEdit::textEdited, this, &ShareDialog::onServerTextEdited);
    connect(m_serverEdit, &QLineEdit::textChanged, this, &ShareDialog::updatePreview);
    connect(m_portSpin, &QSpinBox::valueChanged, this, &ShareDialog::updatePreview);
    connect(m_pathEdit, &QLineEdit::textChanged, this, &ShareDialog::updatePreview);
    connect(m_userEdit, &QLineEdit::textChanged, this, &ShareDialog::updatePreview);
    connect(m_mountPointEdit, &QLineEdit::textChanged, this, &ShareDialog::updatePreview);
}

bool ShareDialog::isSshfs() const {
    return m_protocolCombo->currentData().toString() == QLatin1String("sshfs");
}

QString ShareDialog::shareName() const {
    return m_nameEdit->text().trimmed();
}

QString ShareDialog::shareUri() const {
    return m_normalizedUri;
}

mounts::SavedSshfs ShareDialog::sshfsEntry() const {
    mounts::SavedSshfs entry = m_normalizedSshfs;
    entry.name = shareName();
    entry.mountAtLogin = mountAtLogin();
    return entry;
}

bool ShareDialog::mountAtLogin() const {
    return m_loginCheck->isChecked();
}

void ShareDialog::populateFromUri(const QString &rawUri) {
    const QUrl url(rawUri.trimmed());
    if (!url.isValid())
        return;

    QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("ssh"))
        scheme = QStringLiteral("sftp");

    const QSignalBlocker bProto(m_protocolCombo);
    const QSignalBlocker bServer(m_serverEdit);
    const QSignalBlocker bPort(m_portSpin);
    const QSignalBlocker bPath(m_pathEdit);
    const QSignalBlocker bUser(m_userEdit);

    const int idx = m_protocolCombo->findData(scheme);
    if (idx >= 0)
        m_protocolCombo->setCurrentIndex(idx);

    m_serverEdit->setText(url.host());
    m_portSpin->setValue(url.port() > 0 ? url.port() : 0);

    QString path = url.path();
    if (scheme == QLatin1String("smb") && path.startsWith(QLatin1Char('/')))
        path.remove(0, 1);
    m_pathEdit->setText(path);

    m_userEdit->setText(url.userName());
}

void ShareDialog::populateFromSshfs(const mounts::SavedSshfs &entry) {
    const QSignalBlocker bProto(m_protocolCombo);
    const QSignalBlocker bServer(m_serverEdit);
    const QSignalBlocker bPort(m_portSpin);
    const QSignalBlocker bPath(m_pathEdit);
    const QSignalBlocker bUser(m_userEdit);
    const QSignalBlocker bMp(m_mountPointEdit);

    const int idx = m_protocolCombo->findData(QStringLiteral("sshfs"));
    if (idx >= 0)
        m_protocolCombo->setCurrentIndex(idx);

    m_serverEdit->setText(entry.host);
    m_portSpin->setValue(entry.port > 0 ? entry.port : 0);
    m_pathEdit->setText(entry.remotePath);
    m_userEdit->setText(entry.user);
    m_mountPointEdit->setText(entry.mountPoint);
}

void ShareDialog::onServerTextEdited(const QString &text) {
    const QString trimmed = text.trimmed();
    const qsizetype sep = trimmed.indexOf(QLatin1String("://"));
    if (sep > 0) {
        const QString scheme = trimmed.left(sep).toLower();
        if (scheme == QLatin1String("sshfs") || mounts::isSupportedShareScheme(scheme)) {
            const QUrl url(trimmed);
            if (url.isValid() && !url.host().isEmpty()) {
                populateFromUri(trimmed);
                updateProtocolUi();
                updatePreview();
                adjustSize();
            }
        }
        return;
    }

    if (isSshfs() && trimmed.contains(QLatin1Char(':'))
        && (trimmed.contains(QLatin1Char('@')) || trimmed.contains(QLatin1Char('/'))
            || trimmed.contains(QLatin1String("]:")))) {
        QString user;
        QString host;
        QString remotePath;
        if (mounts::parseSshfsRemote(trimmed, &user, &host, &remotePath)) {
            const QSignalBlocker bServer(m_serverEdit);
            const QSignalBlocker bPath(m_pathEdit);
            const QSignalBlocker bUser(m_userEdit);
            m_serverEdit->setText(host);
            if (!user.isEmpty())
                m_userEdit->setText(user);
            if (!remotePath.isEmpty())
                m_pathEdit->setText(remotePath);
            m_pathEdit->setFocus();
            m_pathEdit->setCursorPosition(m_pathEdit->text().size());
            updatePreview();
        }
    }
}

void ShareDialog::onBrowseMountPoint() {
    QString startDir = m_mountPointEdit->text().trimmed();
    if (startDir.startsWith(QLatin1String("~/")))
        startDir = QDir::homePath() + startDir.mid(1);
    else if (startDir == QLatin1String("~"))
        startDir = QDir::homePath();
    if (startDir.isEmpty() || !QDir(startDir).exists())
        startDir = QDir::homePath();

    const QString chosen = QFileDialog::getExistingDirectory(
        this, tr("Select Local Mount Point"), startDir, QFileDialog::ShowDirsOnly);
    if (!chosen.isEmpty())
        m_mountPointEdit->setText(chosen);
}

void ShareDialog::updateProtocolUi() {
    const QString scheme = m_protocolCombo->currentData().toString();
    const bool sshfs = (scheme == QLatin1String("sshfs"));

    m_form->setRowVisible(m_mountPointRow, sshfs);

    if (sshfs) {
        m_serverEdit->setPlaceholderText(tr("server.local, ~/.ssh/config host, or user@host:/path"));
        m_pathEdit->setPlaceholderText(tr("/path/on/server or relative path (empty = home)"));
        m_userEdit->setPlaceholderText(tr("Optional (uses SSH config or current user)"));
        m_userEdit->setToolTip(tr("Leave empty to use ~/.ssh/config or your local username."));
        m_loginCheck->setText(tr("Mount automatically at login"));

        const bool hasSshfs = !QStandardPaths::findExecutable(QStringLiteral("sshfs")).isEmpty();
        if (hasSshfs) {
            m_noteLabel->setText(tr("Mounts locally via sshfs using your SSH config and keys (or SSH askpass if a password is needed). The mount point directory is created automatically if it does not exist."));
        } else {
            m_noteLabel->setText(tr("sshfs was not found on this system. Install the fuse-sshfs package before connecting."));
        }
    } else {
        m_serverEdit->setPlaceholderText(tr("nas.local or 192.168.1.10 (or paste full URI)"));
        if (scheme == QLatin1String("smb"))
            m_pathEdit->setPlaceholderText(tr("share or share/subfolder (required)"));
        else
            m_pathEdit->setPlaceholderText(tr("/path/on/server (optional)"));
        m_userEdit->setPlaceholderText(tr("Optional (ask when connecting)"));
        m_userEdit->setToolTip(tr("Leave empty to be prompted. For SMB domains, use DOMAIN;username."));
        m_loginCheck->setText(tr("Connect automatically at login"));
        m_noteLabel->setText(tr("Passwords are requested when connecting and saved in your system keyring if remembered."));
    }
}

QString ShareDialog::buildRawUri() const {
    QString host = m_serverEdit->text().trimmed();
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')) && host.size() >= 2)
        host = host.mid(1, host.size() - 2).trimmed();
    if (host.isEmpty())
        return QString();

    QUrl url;
    url.setScheme(m_protocolCombo->currentData().toString());
    url.setHost(host);
    if (m_portSpin->value() > 0)
        url.setPort(m_portSpin->value());

    const QString user = m_userEdit->text().trimmed();
    if (!user.isEmpty())
        url.setUserName(user);

    QString path = m_pathEdit->text().trimmed();
    if (!path.isEmpty()) {
        if (!path.startsWith(QLatin1Char('/')))
            path.prepend(QLatin1Char('/'));
        url.setPath(path);
    }

    return url.toString(QUrl::FullyEncoded);
}

void ShareDialog::updatePreview() {
    m_normalizedUri.clear();
    m_normalizedSshfs = {};
    bool valid = false;
    bool isError = false;
    QString text;

    if (isSshfs()) {
        QString err;
        const QString rawHost = m_serverEdit->text().trimmed();
        const QString rawMp = m_mountPointEdit->text().trimmed();

        const QString host = rawHost.isEmpty() ? QString() : mounts::normalizeSshfsHost(rawHost, &err);
        if (!rawHost.isEmpty() && host.isEmpty()) {
            isError = true;
            text = std::move(err);
        } else {
            const QString user = mounts::normalizeSshfsUser(m_userEdit->text(), &err);
            if (!err.isEmpty()) {
                isError = true;
                text = std::move(err);
            } else {
                const QString remotePath = mounts::normalizeSshfsRemotePath(m_pathEdit->text(), &err);
                if (!err.isEmpty()) {
                    isError = true;
                    text = std::move(err);
                } else if (rawHost.isEmpty()) {
                    text = tr("Enter a server address and local mount point.");
                } else if (rawMp.isEmpty()) {
                    text = tr("Enter a local mount point (e.g. ~/Mounts/%1).").arg(host);
                } else {
                    const QString mountPoint = mounts::normalizeSshfsMountPoint(rawMp, &err);
                    if (mountPoint.isEmpty()) {
                        isError = true;
                        text = std::move(err);
                    } else if (m_usedSshfsMountPoints.contains(mountPoint)) {
                        isError = true;
                        text = tr("Another saved SSHFS mount already uses %1.")
                                   .arg(mounts::shortenHomePath(mountPoint));
                    } else {
                        valid = true;
                        m_normalizedSshfs.host = host;
                        m_normalizedSshfs.port = m_portSpin->value();
                        m_normalizedSshfs.user = user;
                        m_normalizedSshfs.remotePath = remotePath;
                        m_normalizedSshfs.mountPoint = mountPoint;

                        QString remote = mounts::formatSshfsRemote(user, host, remotePath);
                        if (m_normalizedSshfs.port > 0)
                            remote += tr(" (port %1)").arg(m_normalizedSshfs.port);
                        text = tr("Mount: %1 → %2").arg(remote, mounts::shortenHomePath(mountPoint));
                    }
                }
            }
        }
    } else {
        const QString raw = buildRawUri();
        QString err;
        m_normalizedUri = raw.isEmpty() ? QString() : mounts::normalizeShareUri(raw, &err);
        valid = !m_normalizedUri.isEmpty();

        if (valid) {
            text = tr("Address: %1").arg(mounts::sanitizeUri(m_normalizedUri));
        } else if (m_serverEdit->text().trimmed().isEmpty()) {
            text = tr("Enter a server address to preview the share URI.");
        } else {
            isError = true;
            text = std::move(err);
        }
    }

    if (QPushButton *saveBtn = m_buttons->button(QDialogButtonBox::Save))
        saveBtn->setEnabled(valid);

    m_previewLabel->setObjectName(isError ? QStringLiteral("displaysErrorLabel")
                                          : QStringLiteral("settingsRowDescription"));
    m_previewLabel->setText(text);
    m_previewLabel->style()->unpolish(m_previewLabel);
    m_previewLabel->style()->polish(m_previewLabel);
}
