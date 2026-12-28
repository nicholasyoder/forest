// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mountauthdialog.h"

#include "fstyleloader.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

MountAuthDialog::MountAuthDialog(QWidget *parent) : QDialog(parent) {
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowFlag(Qt::WindowStaysOnTopHint);
    setMinimumWidth(fstyleloader::scalePx(360));
}

MountAuthDialog *MountAuthDialog::forPassword(const PasswordOptions &opts, QWidget *parent) {
    auto *dlg = new MountAuthDialog(parent);
    dlg->setWindowTitle(opts.title.isEmpty() ? tr("Authentication Required") : opts.title);
    dlg->setWindowIcon(QIcon::fromTheme(QStringLiteral("dialog-password")));

    auto *root = new QVBoxLayout(dlg);
    root->setSpacing(fstyleloader::scalePx(10));

    auto *header = new QHBoxLayout;
    const int iconPx = fstyleloader::scalePx(32);
    auto *iconLabel = new QLabel;
    iconLabel->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-password")).pixmap(iconPx, iconPx));
    iconLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    auto *msgLabel = new QLabel(opts.message);
    msgLabel->setWordWrap(true);
    header->addWidget(iconLabel, 0, Qt::AlignTop);
    header->addWidget(msgLabel, 1);
    root->addLayout(header);

    auto *form = new QFormLayout;
    if (opts.allowAnonymous) {
        dlg->m_anonCheck = new QCheckBox(tr("Connect anonymously"));
        root->addWidget(dlg->m_anonCheck);
    }

    if (opts.needUsername) {
        dlg->m_userEdit = new QLineEdit(opts.defaultUser);
        form->addRow(tr("Username:"), dlg->m_userEdit);
    }
    if (opts.needDomain) {
        dlg->m_domainEdit = new QLineEdit(opts.defaultDomain);
        form->addRow(tr("Domain:"), dlg->m_domainEdit);
    }
    if (opts.needPassword) {
        dlg->m_passEdit = new QLineEdit;
        dlg->m_passEdit->setEchoMode(QLineEdit::Password);
        form->addRow(tr("Password:"), dlg->m_passEdit);
    }
    if (form->rowCount() > 0)
        root->addLayout(form);

    if (opts.canSave && opts.needPassword) {
        dlg->m_rememberCheck = new QCheckBox(tr("Remember password"));
        root->addWidget(dlg->m_rememberCheck);
    }

    if (dlg->m_anonCheck) {
        connect(dlg->m_anonCheck, &QCheckBox::toggled, dlg, [dlg](bool anon) {
            if (dlg->m_userEdit) dlg->m_userEdit->setEnabled(!anon);
            if (dlg->m_domainEdit) dlg->m_domainEdit->setEnabled(!anon);
            if (dlg->m_passEdit) dlg->m_passEdit->setEnabled(!anon);
            if (dlg->m_rememberCheck) dlg->m_rememberCheck->setEnabled(!anon);
        });
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    root->addWidget(buttons);

    if (dlg->m_userEdit && dlg->m_userEdit->text().isEmpty())
        dlg->m_userEdit->setFocus();
    else if (dlg->m_passEdit)
        dlg->m_passEdit->setFocus();

    return dlg;
}

MountAuthDialog *MountAuthDialog::forQuestion(const QString &title, const QString &message,
                                              const QStringList &choices, QWidget *parent) {
    auto *dlg = new MountAuthDialog(parent);
    dlg->setWindowTitle(title.isEmpty() ? tr("Mount Confirmation") : title);
    dlg->setWindowIcon(QIcon::fromTheme(QStringLiteral("dialog-question")));

    auto *root = new QVBoxLayout(dlg);
    root->setSpacing(fstyleloader::scalePx(10));

    auto *header = new QHBoxLayout;
    const int iconPx = fstyleloader::scalePx(32);
    auto *iconLabel = new QLabel;
    iconLabel->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-question")).pixmap(iconPx, iconPx));
    iconLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    auto *msgLabel = new QLabel(message);
    msgLabel->setWordWrap(true);
    header->addWidget(iconLabel, 0, Qt::AlignTop);
    header->addWidget(msgLabel, 1);
    root->addLayout(header);

    auto *btnRow = new QHBoxLayout;
    btnRow->addStretch();
    bool hasCancelChoice = false;
    for (int i = 0; i < choices.size(); ++i) {
        const QString &label = choices.at(i);
        if (label.compare(QLatin1String("Cancel"), Qt::CaseInsensitive) == 0
            || label.compare(tr("Cancel"), Qt::CaseInsensitive) == 0) {
            hasCancelChoice = true;
        }
        auto *btn = new QPushButton(label);
        connect(btn, &QPushButton::clicked, dlg, [dlg, i] {
            dlg->m_choice = i;
            dlg->accept();
        });
        btnRow->addWidget(btn);
    }
    if (!hasCancelChoice) {
        auto *cancelBtn = new QPushButton(tr("Cancel"));
        connect(cancelBtn, &QPushButton::clicked, dlg, &QDialog::reject);
        btnRow->addWidget(cancelBtn);
    }
    root->addLayout(btnRow);

    return dlg;
}

QString MountAuthDialog::username() const { return m_userEdit ? m_userEdit->text() : QString(); }
QString MountAuthDialog::domain() const { return m_domainEdit ? m_domainEdit->text() : QString(); }
QString MountAuthDialog::password() const { return m_passEdit ? m_passEdit->text() : QString(); }
bool MountAuthDialog::anonymous() const { return m_anonCheck && m_anonCheck->isChecked(); }
bool MountAuthDialog::rememberPassword() const { return m_rememberCheck && m_rememberCheck->isChecked(); }
