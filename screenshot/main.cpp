// SPDX-License-Identifier: LGPL-3.0-or-later

#include "capturecore.h"
#include "clipboard.h"
#include "flogger.h"
#include "launcher.h"
#include "fstyleloader.h"
#include "picker.h"

#include "extforeigntoplevelhandle.h"
#include "foreigntoplevelhandle.h"
#include "screengrab.h"
#include "toplevelcapture.h"
#include "topleveltracker.h"

#include <QElapsedTimer>
#include <QApplication>
#include <QScreen>
#include <QTextStream>
#include <QTimer>

namespace {

enum class Mode { None, Full, Monitor, Window, Region };

struct Args {
    Mode mode = Mode::None;
    QString monitorName;
    int delay = 0;
    capturecore::Options opts;
};

int usage(const QString &problem = {}) {
    QTextStream err(stderr);
    if (!problem.isEmpty())
        err << "forest-screenshot: " << problem << "\n";
    err << "usage: forest-screenshot [--full | --monitor [NAME] | --window | --region]\n"
           "                         [--delay N] [--no-save] [--no-clipboard] [--output FILE]\n";
    return 2;
}

// Returns an exit code, or -1 on success.
int parse(const QStringList &a, Args *out) {
    for (int i = 1; i < a.size(); ++i) {
        const QString &s = a[i];
        auto setMode = [&](Mode m) {
            if (out->mode != Mode::None)
                return false;
            out->mode = m;
            return true;
        };
        if (s == QLatin1String("--full")) {
            if (!setMode(Mode::Full)) return usage("only one capture mode allowed");
        } else if (s == QLatin1String("--window")) {
            if (!setMode(Mode::Window)) return usage("only one capture mode allowed");
        } else if (s == QLatin1String("--region")) {
            if (!setMode(Mode::Region)) return usage("only one capture mode allowed");
        } else if (s == QLatin1String("--monitor")) {
            if (!setMode(Mode::Monitor)) return usage("only one capture mode allowed");
            if (i + 1 < a.size() && !a[i + 1].startsWith(QLatin1String("--")))
                out->monitorName = a[++i];
        } else if (s == QLatin1String("--delay")) {
            bool ok = false;
            if (i + 1 >= a.size() || (out->delay = a[++i].toInt(&ok), !ok || out->delay < 0))
                return usage("--delay needs a non-negative number of seconds");
        } else if (s == QLatin1String("--output")) {
            if (i + 1 >= a.size()) return usage("--output needs a file");
            out->opts.outputFile = a[++i];
        } else if (s == QLatin1String("--no-save")) {
            out->opts.save = false;
        } else if (s == QLatin1String("--no-clipboard")) {
            out->opts.clipboard = false;
        } else {
            return usage("unknown argument " + s);
        }
    }
    if (!out->opts.save && !out->opts.clipboard)
        return usage("--no-save and --no-clipboard together leave nothing to do");
    return -1;
}

// Grabs every output in parallel; calls done with the shots (empty on any failure).
void grabShots(const QList<QScreen *> &screens, QObject *ctx,
               std::function<void(const QList<capturecore::Shot> &)> done) {
    struct State {
        QList<capturecore::Shot> shots;
        int pending;
        bool failed = false;
    };
    if (screens.isEmpty()) {
        done({});
        return;
    }
    auto *st = new State{{}, int(screens.size())};
    for (QScreen *screen : screens) {
        ScreenGrab *grab = ScreenGrab::grabOutput(screen, ctx);
        QObject::connect(grab, &ScreenGrab::finished, ctx, [=](const QImage &img) {
            if (img.isNull())
                st->failed = true;
            else
                st->shots.append({screen, img});
            if (--st->pending > 0)
                return;
            QList<capturecore::Shot> shots = st->failed ? QList<capturecore::Shot>() : st->shots;
            delete st;
            done(shots);
        });
    }
}

void grabScreens(const QList<QScreen *> &screens, QObject *ctx, std::function<void(const QImage &)> done) {
    grabShots(screens, ctx, [done](const QList<capturecore::Shot> &shots) {
        done(shots.isEmpty() ? QImage() : capturecore::compose(shots));
    });
}

void finish(const QImage &image, const capturecore::Options &opts) {
    // The clipboard helper is detached, so exiting right away is safe.
    QCoreApplication::exit(capturecore::deliver(image, opts));
}

// Freeze all outputs, then let the user pick; cancelling exits 0 silently.
void pick(Picker::Mode mode, const capturecore::Options &opts) {
    grabShots(QGuiApplication::screens(), qApp, [=](const QList<capturecore::Shot> &shots) {
        if (shots.isEmpty()) {
            capturecore::notify(QStringLiteral("Screenshot failed"), QStringLiteral("Could not capture the screen"), true);
            QTextStream(stderr) << "forest-screenshot: could not capture the screen\n";
            QCoreApplication::exit(1);
            return;
        }
        auto *picker = new Picker(mode, shots, qApp);
        QObject::connect(picker, &Picker::picked, qApp, [=](const QImage &img) { finish(img, opts); });
        QObject::connect(picker, &Picker::cancelled, qApp, [] { QCoreApplication::exit(0); });
        picker->show();
    });
}

void capture(const Args &args, ToplevelTracker *tracker) {
    QTextStream err(stderr);
    auto failWith = [&](const QString &why) {
        err << "forest-screenshot: " << why << Qt::endl;
        capturecore::notify(QStringLiteral("Screenshot failed"), why, true);
        QCoreApplication::exit(1);
    };

    switch (args.mode) {
    case Mode::Full:
        grabScreens(QGuiApplication::screens(), qApp, [=](const QImage &img) { finish(img, args.opts); });
        break;
    case Mode::Monitor: {
        QScreen *target = nullptr;
        if (args.monitorName.isEmpty()) {
            pick(Picker::Mode::Monitor, args.opts);
            break;
        } else {
            for (QScreen *s : QGuiApplication::screens())
                if (s->name() == args.monitorName)
                    target = s;
            if (!target)
                return failWith("no output named " + args.monitorName);
        }
        grabScreens({target}, qApp, [=](const QImage &img) { finish(img, args.opts); });
        break;
    }
    case Mode::Window: {
        // The wlr<->ext handle pairing completes asynchronously; poll briefly.
        auto *timer = new QTimer(qApp);
        auto *clock = new QElapsedTimer;
        clock->start();
        QObject::connect(timer, &QTimer::timeout, qApp, [=] {
            ExtForeignToplevelHandle *ext = nullptr;
            for (ForeignToplevelHandle *h : tracker->toplevels())
                if (h->isActivated() && h->extHandle() && h->appId() != qApp->applicationName())
                    ext = h->extHandle();
            if (!ext && clock->elapsed() < 2000)
                return;
            timer->stop();
            if (!ext) {
                QTextStream(stderr) << "forest-screenshot: no active window\n";
                capturecore::notify(QStringLiteral("Screenshot failed"), QStringLiteral("No active window"), true);
                QCoreApplication::exit(1);
                return;
            }
            ScreenGrab *grab = ScreenGrab::grabWindow(ext, qApp);
            QObject::connect(grab, &ScreenGrab::finished, qApp,
                             [=](const QImage &img) { finish(img, args.opts); });
        });
        timer->start(50);
        break;
    }
    case Mode::Region:
        pick(Picker::Mode::Region, args.opts);
        break;
    default:
        break;
    }
}

} // namespace

int main(int argc, char *argv[]) {
    // Detached helpers re-exec'd from clipboard::copyPng() / capturecore::deliver().
    if (argc == 2 && QByteArrayView(argv[1]) == "--serve-clipboard")
        return clipboard::serve();
    if (argc >= 2 && QByteArrayView(argv[1]) == "--serve-notify")
        return capturecore::serveNotify(argc, argv);

    QApplication app(argc, argv);
    FLogger::install("screenshot");
    fstyleloader::applypalette(); // overlay colors come from the theme palette

    Args args;
    if (int rc = parse(app.arguments(), &args); rc >= 0)
        return rc;

    ToplevelCapture::preload();
    if (args.mode == Mode::None) {
        // Hidden-launcher/picker windows must not end the app; exit is explicit.
        app.setQuitOnLastWindowClosed(false);
        auto *tracker = new ToplevelTracker(&app, false);
        auto *launcher = new Launcher;
        QObject::connect(launcher, &Launcher::rejected, &app, [] { QCoreApplication::exit(0); });
        QObject::connect(launcher, &Launcher::captureRequested, &app,
                         [&app, tracker](int mode, int delay, bool save, bool clipboard) {
            static constexpr Mode modes[] = {Mode::Full, Mode::Monitor, Mode::Window, Mode::Region};
            Args a;
            a.mode = modes[mode];
            a.opts.save = save;
            a.opts.clipboard = clipboard;
            // The unmap reaches the compositor before our capture requests (same
            // connection), so only a flush margin is needed. For Window the
            // active window is resolved after the delay.
            QTimer::singleShot(50 + delay * 1000, &app, [a, tracker] { capture(a, tracker); });
        });
        launcher->show();
        return app.exec();
    }

    app.setQuitOnLastWindowClosed(false);
    ToplevelTracker *tracker = args.mode == Mode::Window ? new ToplevelTracker(&app, false) : nullptr;
    // One pass lets the capture globals bind before the first isSupported().
    QTimer::singleShot(args.delay * 1000 + 100, &app, [&] { capture(args, tracker); });
    return app.exec();
}
