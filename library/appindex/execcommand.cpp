// SPDX-License-Identifier: LGPL-3.0-or-later

#include "execcommand.h"

#include <QProcess>
#include <QRegularExpression>

namespace {

QString baseName(const QString &path)
{
    return path.section(QLatin1Char('/'), -1);
}

bool isAssignment(const QString &arg)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*="));
    return re.match(arg).hasMatch();
}

// Arguments after env's own options and assignments.
QStringList unwrapEnv(QStringList args)
{
    while (!args.isEmpty()) {
        const QString arg = args.first();
        if (arg == QLatin1String("-S") || arg == QLatin1String("--split-string")) {
            args.removeFirst();
            if (!args.isEmpty())
                args = QProcess::splitCommand(args.takeFirst()) + args;
        } else if (arg == QLatin1String("-u") || arg == QLatin1String("--unset")
                   || arg == QLatin1String("-C") || arg == QLatin1String("--chdir")) {
            args.remove(0, qMin<qsizetype>(2, args.size()));
        } else if (arg.startsWith(QLatin1Char('-')) || isAssignment(arg)) {
            args.removeFirst();
        } else {
            break;
        }
    }
    return args;
}

// The `-c` command line, or the script being run.
QStringList unwrapShell(QStringList args)
{
    bool command = false;
    while (!args.isEmpty() && args.first().startsWith(QLatin1Char('-'))) {
        const QString option = args.takeFirst();
        command |= !option.startsWith(QLatin1String("--")) && option.contains(QLatin1Char('c'));
    }
    if (!command || args.isEmpty())
        return args;

    args = QProcess::splitCommand(args.first());
    while (!args.isEmpty() && (args.first() == QLatin1String("exec") || isAssignment(args.first())))
        args.removeFirst();
    return args;
}

QString flatpakCommand(const QStringList &args)
{
    for (qsizetype i = 0; i < args.size(); ++i) {
        const QString &arg = args[i];
        if (arg.startsWith(QLatin1String("--command=")))
            return baseName(arg.section(QLatin1Char('='), 1));
        if (arg == QLatin1String("--command") && i + 1 < args.size())
            return baseName(args[i + 1]);
        if (!arg.startsWith(QLatin1Char('-')))
            return arg.section(QLatin1Char('.'), -1);
    }
    return {};
}

QString stripAppImage(QString name)
{
    static const QLatin1String extension(".AppImage");
    if (!name.endsWith(extension, Qt::CaseInsensitive))
        return name;
    name.chop(extension.size());

    static const QRegularExpression suffix(
        QStringLiteral("(?<=.)[-_. ](x86[-_]64|x64|amd64|aarch64|arm64|armhf|i[3-6]86|linux(32|64)?"
                       "|v?\\d+(\\.\\d+)*([-_.]?(alpha|beta|rc)[-_.]?\\d*)?|stable|latest|nightly)$"),
        QRegularExpression::CaseInsensitiveOption);
    for (auto match = suffix.match(name); match.hasMatch(); match = suffix.match(name))
        name.truncate(match.capturedStart());
    return name;
}

} // namespace

QString appindex::commandName(QStringList args)
{
    // Each unwrap consumes input, so this terminates.
    while (!args.isEmpty()) {
        const QString name = baseName(args.takeFirst());
        if (name == QLatin1String("env")) {
            args = unwrapEnv(args);
        } else if (name == QLatin1String("sh") || name == QLatin1String("bash")) {
            args = unwrapShell(args);
        } else if (name == QLatin1String("flatpak") && args.value(0) == QLatin1String("run")) {
            return flatpakCommand(args.mid(1));
        } else if (name == QLatin1String("snap") && args.value(0) == QLatin1String("run")) {
            for (const QString &arg : args.mid(1)) {
                if (!arg.startsWith(QLatin1Char('-')))
                    return arg;
            }
            return {};
        } else {
            return stripAppImage(name);
        }
    }
    return {};
}
