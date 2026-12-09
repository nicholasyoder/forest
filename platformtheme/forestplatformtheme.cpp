// SPDX-License-Identifier: LGPL-3.0-or-later

#include "forestplatformtheme.h"

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPixmapCache>
#include <QSettings>
#include <QWindow>
#include <qpa/qwindowsysteminterface.h>

#include "foresticonengine.h"
#include <forest-theme/foresttheme.h>

namespace {

QPalette buildPalette(const QString &dir, const QStringList &layers, Qt::ColorScheme scheme,
                      const QColor &accent, bool *found)
{
    QPalette base;
    // Seed unconfigured roles (BrightText, Inactive, Disabled) from dark/light defaults before overlaying theme.conf.
    if (scheme == Qt::ColorScheme::Dark) {
        base = QPalette(QColor(0x32, 0x32, 0x32), QColor(0x1e, 0x1e, 0x1e));
        base.setColor(QPalette::BrightText, Qt::white);
    } else {
        base = QPalette(QColor(0xf5, 0xf5, 0xf5), QColor(0xeb, 0xeb, 0xeb));
        base.setColor(QPalette::BrightText, Qt::black);
    }
    QPalette pal = foresttheme::palette(dir, layers, base, found);
    if (*found) {
        foresttheme::applyAccent(pal, accent);
        const QColor link = pal.color(QPalette::Link);
        pal.setColor(QPalette::All, QPalette::LinkVisited,
                     scheme == Qt::ColorScheme::Dark ? link.lighter(115) : link.darker(120));
        const QColor hi = pal.color(QPalette::Highlight);
        pal.setColor(QPalette::Disabled, QPalette::Highlight, pal.color(QPalette::Mid));
        pal.setColor(QPalette::Disabled, QPalette::HighlightedText, pal.color(QPalette::Disabled, QPalette::Text));
        pal.setColor(QPalette::Inactive, QPalette::Highlight,
                     scheme == Qt::ColorScheme::Dark ? hi.darker(135) : hi.lighter(125));
    }
    return pal;
}

} // namespace

ForestPlatformTheme::ForestPlatformTheme()
    : QGenericUnixTheme()
    , m_helper(new QObject)
    // Avoid default-constructing QFont here: QFont() snapshots QGuiApplication::font() before platform_theme is set.
    , m_systemFont(foresttheme::defaultSystemFontFamily(), static_cast<int>(foresttheme::defaultSystemFontSize()))
    , m_fixedFont(foresttheme::defaultFixedFontFamily(), static_cast<int>(foresttheme::defaultFixedFontSize()))
{
    m_fixedFont.setStyleHint(QFont::TypeWriter);
    reloadConfig();

    // Defer watcher setup until QGuiApplication finishes constructing its event dispatcher.
    QTimer::singleShot(0, m_helper, [this]() {
        startWatcher();
    });
}

ForestPlatformTheme::~ForestPlatformTheme()
{
    delete m_helper;
}

QString ForestPlatformTheme::configDirPath()
{
    const QString cfg = qEnvironmentVariable("XDG_CONFIG_HOME");
    const QString base = cfg.isEmpty() ? QDir::home().filePath(QStringLiteral(".config")) : cfg;
    return QDir(base).filePath(QStringLiteral("Forest"));
}

QString ForestPlatformTheme::configFilePath()
{
    return QDir(configDirPath()).filePath(QStringLiteral("Forest.conf"));
}

bool ForestPlatformTheme::reloadConfig(bool *fontChanged)
{
    QSettings conf(configFilePath(), QSettings::IniFormat);
    const QString themeName = conf.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
    const QString iconTheme = conf.value(QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();
    const QColor accent(conf.value(QStringLiteral("accent_color")).toString());
    const QFont systemFont = foresttheme::toQFont(foresttheme::readSystemFont(conf), false);
    const QFont fixedFont = foresttheme::toQFont(foresttheme::readFixedFont(conf), true);

    const QString dir = foresttheme::defaultDir();
    const QStringList layers = foresttheme::chain(dir, themeName);
    const Qt::ColorScheme scheme = foresttheme::colorScheme(dir, layers);
    bool hasPalette = false;
    const QPalette pal = buildPalette(dir, layers, scheme, accent, &hasPalette);

    const bool fontsDiffer = (systemFont != m_systemFont) || (fixedFont != m_fixedFont);
    if (fontChanged)
        *fontChanged = fontsDiffer;

    const bool changed = (themeName != m_themeName)
                      || (iconTheme != m_iconTheme)
                      || (scheme != m_colorScheme)
                      || (hasPalette != m_hasPalette)
                      || (hasPalette && pal != m_palette)
                      || fontsDiffer;

    m_themeName = themeName;
    m_iconTheme = iconTheme;
    m_colorScheme = scheme;
    m_hasPalette = hasPalette;
    m_palette = pal;
    m_systemFont = systemFont;
    m_fixedFont = fixedFont;
    return changed;
}

void ForestPlatformTheme::startWatcher()
{
    if (m_watcher)
        return;
    m_watcher = new QFileSystemWatcher(m_helper);
    m_debounce = new QTimer(m_helper);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(50);

    watchConfigPaths();

    auto schedule = [this]() {
        watchConfigPaths();
        m_debounce->start();
    };
    QObject::connect(m_watcher, &QFileSystemWatcher::fileChanged, m_helper, schedule);
    QObject::connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_helper, schedule);
    QObject::connect(m_debounce, &QTimer::timeout, m_helper, [this]() { onConfigChanged(); });
}

void ForestPlatformTheme::watchConfigPaths()
{
    // Watch both the directory and the file: QSettings saves atomically via rename.
    const QString dir = configDirPath();
    const QString file = configFilePath();
    if (QFileInfo::exists(dir) && !m_watcher->directories().contains(dir))
        m_watcher->addPath(dir);
    if (QFileInfo::exists(file) && !m_watcher->files().contains(file))
        m_watcher->addPath(file);
}

void ForestPlatformTheme::onConfigChanged()
{
    bool fontChanged = false;
    if (!reloadConfig(&fontChanged))
        return;

    // Deliver synchronously so app_font, palette, and icon loader are updated before notifying widgets.
    QWindowSystemInterface::handleThemeChange<QWindowSystemInterface::SynchronousDelivery>();

    if (fontChanged && qGuiApp) {
        // processThemeChanged() updates app_font without sending ApplicationFontChange to widgets.
        QEvent fontEv(QEvent::ApplicationFontChange);
        QCoreApplication::sendEvent(qGuiApp, &fontEv);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::ApplicationFontChange);
    }

    QPixmapCache::clear();
    for (QWindow *w : QGuiApplication::topLevelWindows()) {
        QEvent ev(QEvent::ThemeChange);
        QCoreApplication::sendEvent(w, &ev);
        w->requestUpdate();
    }
}

const QPalette *ForestPlatformTheme::palette(Palette type) const
{
    if (m_hasPalette && type == SystemPalette)
        return &m_palette;
    return QGenericUnixTheme::palette(type);
}

const QFont *ForestPlatformTheme::font(Font type) const
{
    switch (type) {
    case SystemFont:
    case TitleBarFont:
        return &m_systemFont;
    case FixedFont:
        return &m_fixedFont;
    default:
        return QGenericUnixTheme::font(type);
    }
}

QVariant ForestPlatformTheme::themeHint(ThemeHint hint) const
{
    switch (hint) {
    case SystemIconThemeName:
        return m_iconTheme;
    case SystemIconFallbackThemeName:
        return QStringLiteral("hicolor");
    case ShowIconsInMenus:
        return true;
    case ShowShortcutsInContextMenus:
        return true;
    case DialogButtonBoxButtonsHaveIcons:
        return true;
    case ToolButtonStyle:
        return int(Qt::ToolButtonFollowStyle);
    case UnderlineShortcut:
        return true;
    default:
        return QGenericUnixTheme::themeHint(hint);
    }
}

Qt::ColorScheme ForestPlatformTheme::colorScheme() const
{
    return m_colorScheme;
}

QIcon ForestPlatformTheme::fileIcon(const QFileInfo &fileInfo, QPlatformTheme::IconOptions) const
{
    return xdgFileIcon(fileInfo);
}

QIconEngine *ForestPlatformTheme::createIconEngine(const QString &iconName) const
{
    return new ForestIconEngine(iconName);
}
