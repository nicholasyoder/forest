// SPDX-License-Identifier: LGPL-3.0-or-later

#include "capturecore.h"

#include "clipboard.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDir>
#include <QFileDevice>
#include <QFileInfo>
#include <QPainter>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QScreen>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

namespace {

// Rounds each edge independently so adjacent rects meet without gaps or 1px overlap.
QRect scaleRect(const QRect &r, const QPoint &origin, qreal sx, qreal sy) {
    const int x1 = qRound((r.x() - origin.x()) * sx);
    const int y1 = qRound((r.y() - origin.y()) * sy);
    const int x2 = qRound((r.x() + r.width() - origin.x()) * sx);
    const int y2 = qRound((r.y() + r.height() - origin.y()) * sy);
    return QRect(x1, y1, x2 - x1, y2 - y1);
}

QDBusMessage buildNotifyCall(const QString &summary, const QString &body, bool failure,
                             const QString &imagePath, const QStringList &actions) {
    QDBusMessage m = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    QVariantMap hints;
    hints.insert(QStringLiteral("desktop-entry"), QStringLiteral("forest-screenshot"));
    if (failure)
        hints.insert(QStringLiteral("urgency"), QVariant::fromValue(uchar(2)));
    if (!imagePath.isEmpty())
        hints.insert(QStringLiteral("image-path"), QUrl::fromLocalFile(imagePath).toString());
    m << QStringLiteral("Screenshot") << uint(0)
      << (failure ? QStringLiteral("dialog-error") : QStringLiteral("camera-photo"))
      << summary << body << actions << hints << -1;
    return m;
}

class NotifyWatcher : public QObject {
    Q_OBJECT

public:
    explicit NotifyWatcher(const QString &absPath, QObject *parent = nullptr)
        : QObject(parent), m_path(absPath) {}

    void setId(uint id) { m_id = id; }

public slots:
    void onActivationToken(uint id, const QString &token) {
        if (m_id != 0 && id == m_id)
            m_token = token;
    }
    void onActionInvoked(uint id, const QString &key) {
        if (m_id == 0 || id != m_id)
            return;
        if (key == QLatin1String("open") || key == QLatin1String("default")) {
            QProcess proc;
            proc.setProgram(QStringLiteral("xdg-open"));
            proc.setArguments({m_path});
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            if (!m_token.isEmpty())
                env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), m_token);
            else
                env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
            proc.setProcessEnvironment(env);
            proc.startDetached();
            QCoreApplication::quit();
        }
    }
    void onNotificationClosed(uint id, uint) {
        if (m_id != 0 && id == m_id)
            QCoreApplication::quit();
    }

private:
    QString m_path;
    QString m_token;
    uint m_id = 0;
};

} // namespace

QImage capturecore::crop(const QList<Shot> &shots, const QRect &region) {
    if (shots.isEmpty() || region.isEmpty())
        return {};
    qreal scale = 1.0;
    for (const Shot &s : shots) {
        if (!s.screen || s.image.isNull())
            continue;
        const QRect g = s.screen->geometry();
        if (!g.isEmpty() && g.intersects(region))
            scale = qMax(scale, qMax(qreal(s.image.width()) / g.width(), qreal(s.image.height()) / g.height()));
    }
    const QRect outBounds = scaleRect(region, QPoint(0, 0), scale, scale);
    if (outBounds.isEmpty())
        return {};
    QImage out(outBounds.size(), QImage::Format_ARGB32_Premultiplied);
    if (out.isNull())
        return {};
    out.fill(Qt::black);
    QPainter p(&out);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    for (const Shot &s : shots) {
        if (!s.screen || s.image.isNull())
            continue;
        const QRect g = s.screen->geometry();
        if (g.isEmpty())
            continue;
        const QRect i = g.intersected(region);
        if (i.isEmpty())
            continue;
        const qreal sx = qreal(s.image.width()) / g.width(), sy = qreal(s.image.height()) / g.height();
        const QRect target = scaleRect(i, QPoint(0, 0), scale, scale).translated(-outBounds.topLeft());
        const QRect source = scaleRect(i, g.topLeft(), sx, sy).intersected(s.image.rect());
        if (!target.isEmpty() && !source.isEmpty())
            p.drawImage(target, s.image, source);
    }
    return out;
}

QImage capturecore::compose(const QList<Shot> &shots) {
    if (shots.isEmpty())
        return {};
    if (shots.size() == 1)
        return shots.first().image;
    QRect bounds;
    for (const Shot &s : shots)
        if (s.screen)
            bounds |= s.screen->geometry();
    return bounds.isEmpty() ? QImage() : crop(shots, bounds);
}

QString capturecore::autoPath() {
    // xdg-user-dir semantics: PICTURES unset resolves to $HOME.
    QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (pictures.isEmpty() || pictures == QDir::homePath())
        pictures = QDir::homePath() + QStringLiteral("/Pictures");
    const QString dir = pictures + QStringLiteral("/Screenshots");
    if (!QDir().mkpath(dir))
        return {};

    const QString base = dir + QStringLiteral("/Screenshot_")
        + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    QString file = base + QStringLiteral(".png");
    for (int n = 2; QFileInfo::exists(file); ++n)
        file = QStringLiteral("%1_%2.png").arg(base).arg(n);
    return file;
}

void capturecore::notify(const QString &summary, const QString &body, bool failure, const QString &imagePath) {
    // Blocking so the message is sent before we exit; short in case no daemon runs.
    QDBusConnection::sessionBus().call(buildNotifyCall(summary, body, failure, imagePath, {}), QDBus::Block, 1000);
}

int capturecore::serveNotify(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() < 4)
        return 1;
    const QString absPath = args[2];
    const QString body = args[3];

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return 0;

    NotifyWatcher watcher(absPath);
    constexpr auto kSvc = "org.freedesktop.Notifications";
    constexpr auto kPath = "/org/freedesktop/Notifications";
    bus.connect(QString::fromLatin1(kSvc), QString::fromLatin1(kPath), QString::fromLatin1(kSvc),
                QStringLiteral("ActivationToken"), &watcher, SLOT(onActivationToken(uint,QString)));
    bus.connect(QString::fromLatin1(kSvc), QString::fromLatin1(kPath), QString::fromLatin1(kSvc),
                QStringLiteral("ActionInvoked"), &watcher, SLOT(onActionInvoked(uint,QString)));
    bus.connect(QString::fromLatin1(kSvc), QString::fromLatin1(kPath), QString::fromLatin1(kSvc),
                QStringLiteral("NotificationClosed"), &watcher, SLOT(onNotificationClosed(uint,uint)));

    QDBusServiceWatcher svcWatcher(QString::fromLatin1(kSvc), bus, QDBusServiceWatcher::WatchForUnregistration);
    QObject::connect(&svcWatcher, &QDBusServiceWatcher::serviceUnregistered, &app, &QCoreApplication::quit);

    const QStringList actions{QStringLiteral("default"), QStringLiteral("Open"),
                              QStringLiteral("open"), QStringLiteral("Open")};
    QDBusMessage reply = bus.call(buildNotifyCall(QStringLiteral("Screenshot saved"), body, false, absPath, actions),
                                  QDBus::Block, 1000);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return 0;
    const uint id = reply.arguments().first().toUInt();
    if (id == 0)
        return 0;
    watcher.setId(id);

    // Safety cap if a third-party daemon never emits NotificationClosed.
    QTimer::singleShot(5 * 60 * 1000, &app, &QCoreApplication::quit);
    return app.exec();
}

int capturecore::deliver(const QImage &image, const Options &opts) {
    QTextStream err(stderr);
    auto fail = [&](const QString &why) {
        err << "forest-screenshot: " << why << Qt::endl;
        notify(QStringLiteral("Screenshot failed"), why, true);
        return 1;
    };

    if (image.isNull())
        return fail(QStringLiteral("Could not capture the screen"));

    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    if (!image.save(&buf, "PNG"))
        return fail(QStringLiteral("Could not encode the screenshot"));

    QString path;
    if (opts.save) {
        path = opts.outputFile.isEmpty() ? autoPath() : opts.outputFile;
        if (path.isEmpty())
            return fail(QStringLiteral("Could not save the screenshot"));
        QSaveFile f(path);
        // Restrict permissions before writing pixel data so the temp file is never world-readable.
        if (!f.open(QIODevice::WriteOnly)
            || !f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
            || f.write(png) != png.size()
            || !f.commit()) {
            f.cancelWriting();
            return fail(QStringLiteral("Could not save the screenshot"));
        }
    }

    bool copied = true;
    if (opts.clipboard) {
        copied = clipboard::copyPng(png);
        if (!copied)
            err << "forest-screenshot: clipboard copy failed" << Qt::endl;
    }

    QString body = path.isEmpty() ? QStringLiteral("Copied to the clipboard") : path;
    if (!copied)
        body += QStringLiteral("\n(clipboard copy failed)");
    if (!path.isEmpty()) {
        const QString absPath = QFileInfo(path).absoluteFilePath();
        QProcess proc;
        proc.setProgram(QCoreApplication::applicationFilePath());
        proc.setArguments({QStringLiteral("--serve-notify"), absPath, body});
        proc.setStandardInputFile(QProcess::nullDevice());
        proc.setStandardOutputFile(QProcess::nullDevice());
        proc.setStandardErrorFile(QProcess::nullDevice());
        if (!proc.startDetached())
            notify(QStringLiteral("Screenshot saved"), body, false, absPath);
    } else {
        notify(QStringLiteral("Screenshot copied"), body, false);
    }
    return 0;
}

#include "capturecore.moc"
