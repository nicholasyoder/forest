// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DRIVEDIALOG_H
#define DRIVEDIALOG_H

#include "mountitem.h"

#include <QDialog>
#include <QString>

class QCheckBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPushButton;

class DriveDialog : public QDialog {
    Q_OBJECT

public:
    explicit DriveDialog(const mounts::MountItem &item, bool remountAtLogin,
                         bool supportsRemount, QWidget *parent = nullptr);

    bool mountAtLogin() const;
    QString customMountPoint() const;
    bool mountPointChanged() const;
    bool remountChanged() const;

private:
    void onBrowse();
    void updateState();

    QString m_initialMountPoint;
    bool m_initialRemount = false;
    bool m_canEditMountPoint = false;

    QCheckBox *m_customPathCheck = nullptr;
    QLineEdit *m_pathEdit = nullptr;
    QPushButton *m_browseBtn = nullptr;
    QLabel *m_pathErrorLabel = nullptr;
    QLabel *m_pathWarningLabel = nullptr;
    QCheckBox *m_loginCheck = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    QString m_normalizedPath;
};

#endif // DRIVEDIALOG_H
