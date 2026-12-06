// SPDX-License-Identifier: LGPL-3.0-or-later

#include "diagnosticreport.h"

#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QWidget>

namespace diagnosticreport {

void saveBundle(QWidget *parent, QPushButton *triggerButton) {
    const QString exe = QStandardPaths::findExecutable(QStringLiteral("forest-report"));
    if (exe.isEmpty()) {
        QMessageBox::warning(parent, QStringLiteral("Diagnostic Report"),
                             QStringLiteral("Could not find 'forest-report' in PATH."));
        return;
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString defaultPath = QDir::home().filePath(QStringLiteral("forest-report-%1.zip").arg(stamp));
    const QString dest = QFileDialog::getSaveFileName(
        parent,
        QStringLiteral("Save Diagnostic Report"),
        defaultPath,
        QStringLiteral("ZIP Archives (*.zip)"));
    if (dest.isEmpty())
        return;

    const QString origText = triggerButton ? triggerButton->text() : QString();
    QPointer<QPushButton> safeBtn(triggerButton);
    QPointer<QWidget> safeParent(parent);
    if (safeBtn) {
        safeBtn->setEnabled(false);
        safeBtn->setText(QStringLiteral("Collecting..."));
    }

    auto *proc = new QProcess(parent);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), proc,
                     [proc, safeBtn, safeParent, origText, dest](int exitCode, QProcess::ExitStatus status) {
        if (safeBtn) {
            safeBtn->setEnabled(true);
            safeBtn->setText(origText);
        }
        const QString output = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
        if (status == QProcess::NormalExit && exitCode == 0) {
            const QString savedPath = output.isEmpty() ? dest : output.section('\n', 0, 0);
            QMessageBox::information(safeParent, QStringLiteral("Diagnostic Report Saved"),
                                     QStringLiteral("Redacted diagnostic bundle saved to:\n%1").arg(savedPath));
        } else {
            QMessageBox::warning(safeParent, QStringLiteral("Diagnostic Report Failed"),
                                 output.isEmpty()
                                     ? QStringLiteral("forest-report exited with code %1.").arg(exitCode)
                                     : output);
        }
        proc->deleteLater();
    });
    QObject::connect(proc, &QProcess::errorOccurred, proc,
                     [proc, safeBtn, safeParent, origText](QProcess::ProcessError) {
        if (safeBtn) {
            safeBtn->setEnabled(true);
            safeBtn->setText(origText);
        }
        QMessageBox::warning(safeParent, QStringLiteral("Diagnostic Report Failed"), proc->errorString());
        proc->deleteLater();
    });

    proc->start(exe, {QStringLiteral("-o"), dest});
}

} // namespace diagnosticreport
