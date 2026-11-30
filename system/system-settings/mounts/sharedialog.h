// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SHAREDIALOG_H
#define SHAREDIALOG_H

#include "mountsconfig.h"

#include <QDialog>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QWidget;

class ShareDialog : public QDialog {
    Q_OBJECT

public:
    explicit ShareDialog(const mounts::SavedShare &initial = {}, bool editing = false,
                         const QStringList &usedSshfsMountPoints = {}, QWidget *parent = nullptr);
    explicit ShareDialog(const mounts::SavedSshfs &initial, bool editing = false,
                         const QStringList &usedSshfsMountPoints = {}, QWidget *parent = nullptr);

    bool isSshfs() const;
    QString shareName() const;
    QString shareUri() const;
    mounts::SavedSshfs sshfsEntry() const;
    bool mountAtLogin() const;

private:
    void initUi(bool editing, const QString &initialName, bool initialLogin);
    void populateFromUri(const QString &rawUri);
    void populateFromSshfs(const mounts::SavedSshfs &entry);
    void onServerTextEdited(const QString &text);
    void onBrowseMountPoint();
    void updateProtocolUi();
    void updatePreview();
    QString buildRawUri() const;

    QFormLayout *m_form = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QComboBox *m_protocolCombo = nullptr;
    QLineEdit *m_serverEdit = nullptr;
    QSpinBox *m_portSpin = nullptr;
    QLineEdit *m_pathEdit = nullptr;
    QLineEdit *m_userEdit = nullptr;
    QWidget *m_mountPointRow = nullptr;
    QLineEdit *m_mountPointEdit = nullptr;
    QPushButton *m_browseBtn = nullptr;
    QCheckBox *m_loginCheck = nullptr;
    QLabel *m_previewLabel = nullptr;
    QLabel *m_noteLabel = nullptr;
    QDialogButtonBox *m_buttons = nullptr;

    QStringList m_usedSshfsMountPoints;
    QString m_normalizedUri;
    mounts::SavedSshfs m_normalizedSshfs;
};

#endif // SHAREDIALOG_H
