// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SHAREDIALOG_H
#define SHAREDIALOG_H

#include "mountsconfig.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QSpinBox;

class ShareDialog : public QDialog {
    Q_OBJECT

public:
    explicit ShareDialog(const mounts::SavedShare &initial = {}, bool editing = false,
                         QWidget *parent = nullptr);

    QString shareName() const;
    QString shareUri() const;
    bool mountAtLogin() const;

private:
    void populateFromUri(const QString &rawUri);
    void onServerTextEdited(const QString &text);
    void updatePlaceholders();
    void updatePreview();
    QString buildRawUri() const;

    QLineEdit *m_nameEdit = nullptr;
    QComboBox *m_protocolCombo = nullptr;
    QLineEdit *m_serverEdit = nullptr;
    QSpinBox *m_portSpin = nullptr;
    QLineEdit *m_pathEdit = nullptr;
    QLineEdit *m_userEdit = nullptr;
    QCheckBox *m_loginCheck = nullptr;
    QLabel *m_previewLabel = nullptr;
    QDialogButtonBox *m_buttons = nullptr;
    QString m_normalizedUri;
};

#endif // SHAREDIALOG_H
