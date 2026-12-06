// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DIAGNOSTICREPORT_H
#define DIAGNOSTICREPORT_H

class QPushButton;
class QWidget;

namespace diagnosticreport {

// Prompts for a destination .zip path and runs `forest-report` asynchronously.
void saveBundle(QWidget *parent, QPushButton *triggerButton = nullptr);

} // namespace diagnosticreport

#endif // DIAGNOSTICREPORT_H
