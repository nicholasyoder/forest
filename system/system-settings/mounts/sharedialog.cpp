// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sharedialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

ShareDialog::ShareDialog(const mounts::SavedShare &initial, bool editing, QWidget *parent)
    : QDialog(parent) {
    setWindowTitle(editing ? tr("Edit Network Share") : tr("Add Network Share"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("folder-remote")));
    setMinimumWidth(440);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_nameEdit = new QLineEdit(initial.name, this);
    m_nameEdit->setPlaceholderText(tr("Optional (derived from address)"));
    form->addRow(tr("Name:"), m_nameEdit);

    m_protocolCombo = new QComboBox(this);
    m_protocolCombo->addItem(tr("SMB (Windows Share)"), QStringLiteral("smb"));
    m_protocolCombo->addItem(tr("SFTP (SSH)"), QStringLiteral("sftp"));
    m_protocolCombo->addItem(tr("WebDAV (HTTPS)"), QStringLiteral("davs"));
    m_protocolCombo->addItem(tr("WebDAV (HTTP)"), QStringLiteral("dav"));
    m_protocolCombo->addItem(tr("FTP"), QStringLiteral("ftp"));
    m_protocolCombo->addItem(tr("FTPS"), QStringLiteral("ftps"));
    m_protocolCombo->addItem(tr("NFS"), QStringLiteral("nfs"));
    form->addRow(tr("Protocol:"), m_protocolCombo);

    m_serverEdit = new QLineEdit(this);
    m_serverEdit->setPlaceholderText(tr("nas.local or 192.168.1.10 (or paste full URI)"));
    form->addRow(tr("Server:"), m_serverEdit);

    m_portSpin = new QSpinBox(this);
    m_portSpin->setRange(0, 65535);
    m_portSpin->setSpecialValueText(tr("Default"));
    m_portSpin->setValue(0);
    form->addRow(tr("Port:"), m_portSpin);

    m_pathEdit = new QLineEdit(this);
    form->addRow(tr("Share / Path:"), m_pathEdit);

    m_userEdit = new QLineEdit(this);
    m_userEdit->setPlaceholderText(tr("Optional (ask when connecting)"));
    m_userEdit->setToolTip(tr("Leave empty to be prompted. For SMB domains, use DOMAIN;username."));
    form->addRow(tr("Username:"), m_userEdit);

    root->addLayout(form);

    m_loginCheck = new QCheckBox(tr("Connect automatically at login"), this);
    m_loginCheck->setChecked(initial.mountAtLogin);
    root->addWidget(m_loginCheck);

    m_previewLabel = new QLabel(this);
    m_previewLabel->setWordWrap(true);
    m_previewLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(m_previewLabel);

    auto *noteLabel = new QLabel(
        tr("Passwords are requested when connecting and saved in your system keyring if remembered."), this);
    noteLabel->setObjectName(QStringLiteral("settingsNoteLabel"));
    noteLabel->setWordWrap(true);
    root->addWidget(noteLabel);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(m_buttons);

    connect(m_protocolCombo, &QComboBox::currentIndexChanged, this, [this] {
        updatePlaceholders();
        updatePreview();
    });
    connect(m_serverEdit, &QLineEdit::textEdited, this, &ShareDialog::onServerTextEdited);
    connect(m_serverEdit, &QLineEdit::textChanged, this, &ShareDialog::updatePreview);
    connect(m_portSpin, &QSpinBox::valueChanged, this, &ShareDialog::updatePreview);
    connect(m_pathEdit, &QLineEdit::textChanged, this, &ShareDialog::updatePreview);
    connect(m_userEdit, &QLineEdit::textChanged, this, &ShareDialog::updatePreview);

    if (!initial.uri.isEmpty())
        populateFromUri(initial.uri);

    updatePlaceholders();
    updatePreview();

    if (m_serverEdit->text().isEmpty())
        m_serverEdit->setFocus();
    else
        m_nameEdit->setFocus();
}

QString ShareDialog::shareName() const {
    return m_nameEdit->text().trimmed();
}

QString ShareDialog::shareUri() const {
    return m_normalizedUri;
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

void ShareDialog::onServerTextEdited(const QString &text) {
    const QString trimmed = text.trimmed();
    const qsizetype sep = trimmed.indexOf(QLatin1String("://"));
    if (sep <= 0)
        return;

    const QString scheme = trimmed.left(sep).toLower();
    if (!mounts::isSupportedShareScheme(scheme))
        return;

    const QUrl url(trimmed);
    if (!url.isValid() || url.host().isEmpty())
        return;

    populateFromUri(trimmed);
    updatePlaceholders();
    updatePreview();
}

void ShareDialog::updatePlaceholders() {
    const QString scheme = m_protocolCombo->currentData().toString();
    if (scheme == QLatin1String("smb"))
        m_pathEdit->setPlaceholderText(tr("share or share/subfolder (required)"));
    else
        m_pathEdit->setPlaceholderText(tr("/path/on/server (optional)"));
}

QString ShareDialog::buildRawUri() const {
    const QString host = m_serverEdit->text().trimmed();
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
    const QString raw = buildRawUri();
    QString err;
    m_normalizedUri = raw.isEmpty() ? QString() : mounts::normalizeShareUri(raw, &err);

    const bool valid = !m_normalizedUri.isEmpty();
    if (QPushButton *saveBtn = m_buttons->button(QDialogButtonBox::Save))
        saveBtn->setEnabled(valid);

    if (valid) {
        m_previewLabel->setObjectName(QStringLiteral("settingsRowDescription"));
        m_previewLabel->setText(tr("Address: %1").arg(mounts::sanitizeUri(m_normalizedUri)));
    } else if (m_serverEdit->text().trimmed().isEmpty()) {
        m_previewLabel->setObjectName(QStringLiteral("settingsRowDescription"));
        m_previewLabel->setText(tr("Enter a server address to preview the share URI."));
    } else {
        m_previewLabel->setObjectName(QStringLiteral("displaysErrorLabel"));
        m_previewLabel->setText(err);
    }
    m_previewLabel->style()->unpolish(m_previewLabel);
    m_previewLabel->style()->polish(m_previewLabel);
}
