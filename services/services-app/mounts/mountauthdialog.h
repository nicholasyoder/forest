// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MOUNTAUTHDIALOG_H
#define MOUNTAUTHDIALOG_H

#include <QDialog>
#include <QString>
#include <QStringList>

class QCheckBox;
class QLineEdit;

class MountAuthDialog : public QDialog {
    Q_OBJECT

public:
    struct PasswordOptions {
        QString title;
        QString message;
        QString defaultUser;
        QString defaultDomain;
        bool needPassword = true;
        bool needUsername = false;
        bool needDomain = false;
        bool allowAnonymous = false;
        bool canSave = false;
    };

    static MountAuthDialog *forPassword(const PasswordOptions &opts, QWidget *parent = nullptr);
    static MountAuthDialog *forQuestion(const QString &title, const QString &message,
                                        const QStringList &choices, QWidget *parent = nullptr);

    QString username() const;
    QString domain() const;
    QString password() const;
    bool anonymous() const;
    bool rememberPassword() const;
    int selectedChoice() const { return m_choice; }

private:
    explicit MountAuthDialog(QWidget *parent = nullptr);

    QLineEdit *m_userEdit = nullptr;
    QLineEdit *m_domainEdit = nullptr;
    QLineEdit *m_passEdit = nullptr;
    QCheckBox *m_anonCheck = nullptr;
    QCheckBox *m_rememberCheck = nullptr;
    int m_choice = -1;
};

#endif // MOUNTAUTHDIALOG_H
