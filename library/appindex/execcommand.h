// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef EXECCOMMAND_H
#define EXECCOMMAND_H

#include <QString>
#include <QStringList>

namespace appindex {

// The program an expanded Exec= line really runs, as a bare name: unwraps env,
// `sh -c`, `flatpak run` and `snap run`, and strips AppImage version suffixes.
QString commandName(QStringList args);

} // namespace appindex

#endif // EXECCOMMAND_H
