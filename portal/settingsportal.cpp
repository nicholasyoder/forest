// SPDX-License-Identifier: LGPL-3.0-or-later

#include "settingsportal.h"

#include <QColor>
#include <QDBusMetaType>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

#include <algorithm>
#include <utility>

QDBusArgument &operator<<(QDBusArgument &arg, const PortalAccentColor &color)
{
    arg.beginStructure();
    arg << color.r << color.g << color.b;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, PortalAccentColor &color)
{
    arg.beginStructure();
    arg >> color.r >> color.g >> color.b;
    arg.endStructure();
    return arg;
}

void SettingsPortal::registerMetaTypes()
{
    qDBusRegisterMetaType<PortalAccentColor>();
    qDBusRegisterMetaType<PortalSettingsMap>();
}

QString SettingsPortal::defaultConfigFilePath()
{
    const QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
    const QString base = cfg.isEmpty() ? QDir::home().filePath(QStringLiteral(".config")) : cfg;
    return QDir(base).filePath(QStringLiteral("Forest/Forest.conf"));
}

bool SettingsPortal::namespaceMatches(const QString &ns, const QStringList &patterns)
{
    if (patterns.isEmpty())
        return true;

    for (const QString &pattern : patterns) {
        if (pattern.isEmpty() || pattern == QLatin1String("*"))
            return true;
        if (pattern == ns)
            return true;
        if (pattern.endsWith(QLatin1Char('*'))) {
            const QStringView prefix = QStringView(pattern).chopped(1);
            if (!prefix.contains(QLatin1Char('*')) && ns.startsWith(prefix))
                return true;
        }
    }
    return false;
}

SettingsPortal::SettingsPortal(QString configFilePath, QString themeDir, QObject *parent)
    : QObject(parent)
    , m_configFilePath(std::move(configFilePath))
    , m_themeDir(std::move(themeDir))
    , m_watcher(new QFileSystemWatcher(this))
    , m_debounce(new QTimer(this))
{
    registerMetaTypes();
    m_state = loadState();

    m_debounce->setSingleShot(true);
    m_debounce->setInterval(50);

    watchConfigPaths();

    auto schedule = [this]() {
        watchConfigPaths();
        m_debounce->start();
    };
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, schedule);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, schedule);
    connect(m_debounce, &QTimer::timeout, this, &SettingsPortal::reload);
}

SettingsPortal::AppearanceState SettingsPortal::loadState() const
{
    QSettings conf(m_configFilePath, QSettings::IniFormat);
    const QString rawTheme = conf.value(QStringLiteral("theme")).toString().trimmed();
    const QString themeName = rawTheme.isEmpty() ? foresttheme::defaultTheme() : rawTheme;
    const QStringList layers = foresttheme::chain(m_themeDir, themeName);

    AppearanceState state;
    switch (foresttheme::colorScheme(m_themeDir, layers)) {
    case Qt::ColorScheme::Dark:
        state.colorScheme = 1u;
        break;
    case Qt::ColorScheme::Light:
        state.colorScheme = 2u;
        break;
    case Qt::ColorScheme::Unknown:
        state.colorScheme = 0u;
        break;
    }

    const QColor overrideAccent(conf.value(QStringLiteral("accent_color")).toString().trimmed());
    const QColor effective = overrideAccent.isValid()
        ? overrideAccent
        : foresttheme::accentColor(m_themeDir, layers);
    if (effective.isValid()) {
        const QColor rgb = effective.toRgb();
        state.hasAccent = true;
        state.accent = {
            std::clamp(rgb.red() / 255.0, 0.0, 1.0),
            std::clamp(rgb.green() / 255.0, 0.0, 1.0),
            std::clamp(rgb.blue() / 255.0, 0.0, 1.0),
        };
    }

    state.contrast = conf.value(QStringLiteral("high_contrast"), false).toBool() ? 1u : 0u;
    return state;
}

void SettingsPortal::watchConfigPaths()
{
    // Watch directory and file: QSettings saves atomically via rename.
    const QString dir = QFileInfo(m_configFilePath).absolutePath();
    const QString parentDir = QFileInfo(dir).absolutePath();

    if (QFileInfo::exists(dir)) {
        if (m_watcher->directories().contains(parentDir) && parentDir != dir)
            m_watcher->removePath(parentDir);
        if (!m_watcher->directories().contains(dir))
            m_watcher->addPath(dir);
        if (QFileInfo::exists(m_configFilePath) && !m_watcher->files().contains(m_configFilePath))
            m_watcher->addPath(m_configFilePath);
    } else if (QFileInfo::exists(parentDir) && !m_watcher->directories().contains(parentDir)) {
        m_watcher->addPath(parentDir);
    }
}

void SettingsPortal::reload()
{
    const AppearanceState next = loadState();
    const QString ns = QLatin1String(kAppearanceNamespace);

    if (next.colorScheme != m_state.colorScheme) {
        m_state.colorScheme = next.colorScheme;
        emit SettingChanged(ns, QStringLiteral("color-scheme"),
                            QDBusVariant(QVariant::fromValue(m_state.colorScheme)));
    }

    if (next.hasAccent != m_state.hasAccent || (next.hasAccent && next.accent != m_state.accent)) {
        m_state.hasAccent = next.hasAccent;
        m_state.accent = next.accent;
        // Per spec, out-of-range RGB signals an unset accent color.
        const PortalAccentColor value = m_state.hasAccent
            ? m_state.accent
            : PortalAccentColor{-1.0, -1.0, -1.0};
        emit SettingChanged(ns, QStringLiteral("accent-color"),
                            QDBusVariant(QVariant::fromValue(value)));
    }

    if (next.contrast != m_state.contrast) {
        m_state.contrast = next.contrast;
        emit SettingChanged(ns, QStringLiteral("contrast"),
                            QDBusVariant(QVariant::fromValue(m_state.contrast)));
    }
}

PortalSettingsMap SettingsPortal::ReadAll(const QStringList &namespaces) const
{
    PortalSettingsMap result;
    const QString ns = QLatin1String(kAppearanceNamespace);
    if (!namespaceMatches(ns, namespaces))
        return result;

    QVariantMap entries;
    entries.insert(QStringLiteral("color-scheme"), QVariant::fromValue(m_state.colorScheme));
    if (m_state.hasAccent)
        entries.insert(QStringLiteral("accent-color"), QVariant::fromValue(m_state.accent));
    entries.insert(QStringLiteral("contrast"), QVariant::fromValue(m_state.contrast));
    result.insert(ns, entries);
    return result;
}

QDBusVariant SettingsPortal::Read(const QString &ns, const QString &key) const
{
    if (ns == QLatin1String(kAppearanceNamespace)) {
        if (key == QLatin1String("color-scheme"))
            return QDBusVariant(QVariant::fromValue(m_state.colorScheme));
        if (key == QLatin1String("accent-color") && m_state.hasAccent)
            return QDBusVariant(QVariant::fromValue(m_state.accent));
        if (key == QLatin1String("contrast"))
            return QDBusVariant(QVariant::fromValue(m_state.contrast));
    }

    if (calledFromDBus()) {
        sendErrorReply(QStringLiteral("org.freedesktop.portal.Error.NotFound"),
                       QStringLiteral("Requested setting not found"));
    }
    return {};
}
