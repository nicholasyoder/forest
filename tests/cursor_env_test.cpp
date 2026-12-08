// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "library/sessionenv/sessionenv.h"
#include "system/system-settings/xcursorparse.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QTemporaryDir>

#include <cstdint>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

void appendU32LE(QByteArray &out, uint32_t v)
{
    out.append(char(v & 0xffu));
    out.append(char((v >> 8) & 0xffu));
    out.append(char((v >> 16) & 0xffu));
    out.append(char((v >> 24) & 0xffu));
}

struct TocSpec {
    uint32_t type;
    uint32_t subtype;
    uint32_t position;
};

QByteArray makeXcursorHeader(const QList<TocSpec> &entries, uint32_t headerLen = 16u, uint32_t magic = 0x72756358u)
{
    QByteArray out;
    appendU32LE(out, magic);
    appendU32LE(out, headerLen);
    appendU32LE(out, 0x00010000u);
    appendU32LE(out, static_cast<uint32_t>(entries.size()));
    while (uint32_t(out.size()) < headerLen)
        out.append('\0');
    for (const TocSpec &e : entries) {
        appendU32LE(out, e.type);
        appendU32LE(out, e.subtype);
        appendU32LE(out, e.position);
    }
    return out;
}

QString makePrivateTempDir(QTemporaryDir &dir)
{
    if (!dir.isValid())
        return {};
    if (chmod(QFile::encodeName(dir.path()).constData(), 0700) != 0)
        return {};
    return dir.path();
}

bool writeRawFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(data) == data.size();
}

qint64 makeDeadPid()
{
    const pid_t pid = fork();
    if (pid == 0)
        _exit(0);
    if (pid > 0) {
        int status = 0;
        waitpid(pid, &status, 0);
    }
    return static_cast<qint64>(pid);
}

void testSessionMarker()
{
    EXPECT(sessionenv::markerFilename("wayland-0") == "forest-session-env.wayland-0",
           "accepts standard wayland display name");
    EXPECT(sessionenv::markerFilename("wayland-12.sock") == "forest-session-env.wayland-12.sock",
           "accepts dots and dashes");
    EXPECT(sessionenv::markerFilename("").isEmpty(), "rejects empty display");
    EXPECT(sessionenv::markerFilename(".").isEmpty(), "rejects dot display");
    EXPECT(sessionenv::markerFilename("..").isEmpty(), "rejects dotdot display");
    EXPECT(sessionenv::markerFilename("sub/wayland-0").isEmpty(), "rejects slash in display");
    EXPECT(sessionenv::markerFilename("wayland 0").isEmpty(), "rejects whitespace in display");
    EXPECT(sessionenv::markerFilename(QString(129, 'a')).isEmpty(), "rejects overly long display");

    QTemporaryDir tmp;
    const QString runtimeDir = makePrivateTempDir(tmp);
    EXPECT(!runtimeDir.isEmpty(), "created private runtime dir");

    EXPECT(!sessionenv::hasActiveSessionEnvMarker(runtimeDir, "wayland-0"),
           "missing marker is inactive");
    EXPECT(sessionenv::writeActivationEnvMarker(runtimeDir, "wayland-0", getpid()),
           "writes activation env marker for wayland-0");
    EXPECT(sessionenv::hasActiveSessionEnvMarker(runtimeDir, "wayland-0"),
           "live marker matches owning display");
    EXPECT(!sessionenv::hasActiveSessionEnvMarker(runtimeDir, "wayland-1"),
           "host marker does not authorize nested display wayland-1");

    // Non-private runtime dir must fail closed.
    EXPECT(chmod(QFile::encodeName(runtimeDir).constData(), 0755) == 0, "widened runtime dir perms");
    EXPECT(!sessionenv::hasActiveSessionEnvMarker(runtimeDir, "wayland-0"),
           "rejects world-readable runtime dir");
    EXPECT(chmod(QFile::encodeName(runtimeDir).constData(), 0700) == 0, "restored runtime dir perms");

    // Dead PID marker must not pass.
    const qint64 deadPid = makeDeadPid();
    EXPECT(deadPid > 0, "obtained reaped child pid");
    EXPECT(sessionenv::writeActivationEnvMarker(runtimeDir, "wayland-2", deadPid),
           "wrote dead-pid marker");
    EXPECT(!sessionenv::hasActiveSessionEnvMarker(runtimeDir, "wayland-2"),
           "dead PID marker is inactive");

    // Clean removal works and rejects symlinks.
    EXPECT(sessionenv::removeActivationEnvMarker(runtimeDir, "wayland-0"),
           "removes regular marker");
    EXPECT(!sessionenv::hasActiveSessionEnvMarker(runtimeDir, "wayland-0"),
           "removed marker is inactive");

    const QString secret = runtimeDir + "/secret";
    EXPECT(writeRawFile(secret, QByteArray::number(getpid()) + '\n'), "wrote symlink target");
    const QString linkPath = runtimeDir + "/" + sessionenv::markerFilename("wayland-3");
    EXPECT(symlink(QFile::encodeName(secret).constData(), QFile::encodeName(linkPath).constData()) == 0,
           "created symlink marker");
    EXPECT(!sessionenv::hasActiveSessionEnvMarker(runtimeDir, "wayland-3"),
           "ignores symlink marker");
    EXPECT(!sessionenv::removeActivationEnvMarker(runtimeDir, "wayland-3"),
           "refuses to unlink symlink marker");
    EXPECT(QFile::exists(secret), "symlink target left intact");

    // Gating: nested display without marker must never push activation env.
    EXPECT(sessionenv::writeActivationEnvMarker(runtimeDir, "wayland-0", getpid()),
           "re-wrote host marker");
    EXPECT(!sessionenv::pushCursorActivationEnvironment(
               "Adwaita", 36, runtimeDir, "wayland-1"),
           "nested display without marker is gated out");
    EXPECT(!sessionenv::pushCursorActivationEnvironment(
               "", 36, runtimeDir, "wayland-0"),
           "empty theme rejected");
    EXPECT(!sessionenv::pushCursorActivationEnvironment(
               "Adwaita", 0, runtimeDir, "wayland-0"),
           "zero size rejected");
}

void testCursorConfigIO()
{
    QTemporaryDir tmp;
    EXPECT(tmp.isValid(), "created temp dir");
    const QString idx = tmp.path() + "/.icons/default/index.theme";

    EXPECT(sessionenv::writeCursorConfig(idx, "Adwaita", 36), "writes cursor index.theme");
    const sessionenv::CursorConfig cfg = sessionenv::readCursorConfig(idx);
    EXPECT(cfg.theme == "Adwaita" && cfg.size == 36, "reads back written cursor config");

    // Reject invalid inputs.
    EXPECT(!sessionenv::writeCursorConfig(idx, "", 24), "rejects empty theme");
    EXPECT(!sessionenv::writeCursorConfig(idx, "Bad\nTheme", 24), "rejects newline in theme");
    EXPECT(!sessionenv::writeCursorConfig(idx, "Adwaita", 0), "rejects non-positive size");

    // Comma-separated Inherits takes the first theme; invalid Size ignored.
    const QString idx2 = tmp.path() + "/comma.theme";
    EXPECT(writeRawFile(idx2, "[Icon Theme]\nInherits=breeze_cursors, Adwaita\nSize=-4\n"),
           "wrote comma-list index.theme");
    const sessionenv::CursorConfig cfg2 = sessionenv::readCursorConfig(idx2);
    EXPECT(cfg2.theme == "breeze_cursors" && cfg2.size == 0,
           "comma-list Inherits takes first and ignores non-positive Size");

    // applyCursorEnv populates QProcessEnvironment.
    QProcessEnvironment env;
    EXPECT(sessionenv::applyCursorEnv(env, idx), "applyCursorEnv returns true");
    EXPECT(env.value("XCURSOR_THEME") == "Adwaita" && env.value("XCURSOR_SIZE") == "36",
           "applyCursorEnv inserts XCURSOR_THEME and XCURSOR_SIZE");
}

void testXcursorParseAndSnap()
{
    constexpr uint32_t kImg = 0xfffd0002u;
    constexpr uint32_t kComment = 0xfffe0001u;

    // Unsorted with duplicates (animated frames) + comment entry + extended 24-byte header.
    const uint32_t tocEnd = 24u + 5u * 12u;
    const QByteArray valid = makeXcursorHeader({
        {kComment, 1u, tocEnd},
        {kImg, 48u, tocEnd + 32u},
        {kImg, 24u, tocEnd + 64u},
        {kImg, 24u, tocEnd + 96u},
        {kImg, 36u, tocEnd + 128u},
    }, 24u);
    const QList<int> parsed = xcursor::parseNominalSizes(valid);
    EXPECT(parsed == QList<int>({24, 36, 48}), "parses, sorts, and deduplicates nominal sizes");

    // Reject bad magic, truncated TOC, chunkPos overlapping TOC, out-of-range subtype.
    EXPECT(xcursor::parseNominalSizes("short").isEmpty(), "rejects truncated header");
    EXPECT(xcursor::parseNominalSizes(makeXcursorHeader({{kImg, 24u, 64u}}, 16u, 0xdeadbeefu)).isEmpty(),
           "rejects bad magic");
    QByteArray truncated = valid;
    truncated.chop(4);
    EXPECT(xcursor::parseNominalSizes(truncated).isEmpty(), "rejects truncated TOC");

    const QByteArray badPos = makeXcursorHeader({
        {kImg, 24u, 8u},     // overlaps header/TOC
        {kImg, 0u, 128u},    // zero subtype
        {kImg, 999u, 128u},  // > max subtype
        {kImg, 32u, 128u},   // valid
    });
    EXPECT(xcursor::parseNominalSizes(badPos) == QList<int>({32}),
           "ignores malformed TOC entries while keeping valid ones");

    // File + symlink + FIFO safety + theme search.
    QTemporaryDir tmp;
    EXPECT(tmp.isValid(), "created temp theme dir");
    const QString cursorsDir = tmp.path() + "/MyTheme/cursors";
    const QString defaultFile = cursorsDir + "/default";
    const QString leftPtr = cursorsDir + "/left_ptr";
    EXPECT(writeRawFile(defaultFile, valid), "wrote cursor file");
    EXPECT(symlink("default", QFile::encodeName(leftPtr).constData()) == 0, "created left_ptr symlink");

    EXPECT(xcursor::readFileNominalSizes(leftPtr) == QList<int>({24, 36, 48}),
           "follows cursor symlink and parses TOC");
    EXPECT(xcursor::themeNominalSizes("MyTheme", {tmp.path()}) == QList<int>({24, 36, 48}),
           "discovers theme nominal sizes");
    EXPECT(xcursor::themeNominalSizes("../MyTheme", {tmp.path()}).isEmpty(),
           "rejects path traversal in theme name");

    // Fallback scan when standard pointer names are absent.
    const QString altFile = tmp.path() + "/AltTheme/cursors/custom_cursor";
    EXPECT(writeRawFile(altFile, valid), "wrote non-standard cursor file");
    EXPECT(xcursor::themeNominalSizes("AltTheme", {tmp.path()}) == QList<int>({24, 36, 48}),
           "falls back to scanning cursors dir");

    // FIFO must not block.
    const QString fifoPath = tmp.path() + "/pipe_cursor";
    EXPECT(mkfifo(QFile::encodeName(fifoPath).constData(), 0600) == 0, "created FIFO");
    EXPECT(xcursor::readFileNominalSizes(fifoPath).isEmpty(), "non-regular FIFO returns empty without blocking");

    // Snapping & stepping.
    const QList<int> adwaita = {24, 30, 36, 48, 72, 96};
    EXPECT(xcursor::snapSize(24, adwaita) == 24, "exact match snaps unchanged");
    EXPECT(xcursor::snapSize(12, adwaita) == 24, "below min snaps to min");
    EXPECT(xcursor::snapSize(120, adwaita) == 96, "above max snaps to max");
    EXPECT(xcursor::snapSize(26, adwaita) == 24, "26 snaps to 24");
    EXPECT(xcursor::snapSize(28, adwaita) == 30, "28 snaps to 30");
    EXPECT(xcursor::snapSize(42, adwaita) == 36, "exact tie picks smaller size (libXcursor convention)");
    EXPECT(xcursor::snapSize(0, {}) == xcursor::kMinFallbackSize, "empty list clamps fallback min");

    EXPECT(xcursor::stepSize(24, 1, adwaita) == 30, "step +1 from 24 -> 30");
    EXPECT(xcursor::stepSize(24, 3, adwaita) == 48, "step +3 from 24 -> 48");
    EXPECT(xcursor::stepSize(96, 1, adwaita) == 96, "step +1 at max clamps");
    EXPECT(xcursor::stepSize(36, -1, adwaita) == 30, "step -1 from 36 -> 30");
    EXPECT(xcursor::stepSize(24, -1, adwaita) == 24, "step -1 at min clamps");
    EXPECT(xcursor::stepSize(25, 1, adwaita) == 30, "off-grid step +1 moves to next higher size");
    EXPECT(xcursor::stepSize(25, -1, adwaita) == 24, "off-grid step -1 moves to next lower size");
    EXPECT(xcursor::stepSize(24, 1, {24}) == 24, "single-size theme stays fixed");
}

void testLiveDBusPush()
{
    QTemporaryDir tmp;
    const QString runtimeDir = makePrivateTempDir(tmp);
    EXPECT(!runtimeDir.isEmpty(), "created private runtime dir for dbus test");
    EXPECT(sessionenv::writeActivationEnvMarker(runtimeDir, "wayland-test", getpid()),
           "wrote marker for wayland-test");
    EXPECT(sessionenv::pushCursorActivationEnvironment(
               "Adwaita", 36, runtimeDir, "wayland-test",
               QDBusConnection::sessionBus(), /*waitForReply=*/true),
           "UpdateActivationEnvironment succeeded on private D-Bus session");
}

} // namespace

int main(int argc, char *argv[])
{
    testSessionMarker();
    testCursorConfigIO();
    testXcursorParseAndSnap();
    if (argc > 1 && QString::fromLocal8Bit(argv[1]) == QLatin1String("--dbus-live")) {
        QCoreApplication app(argc, argv);
        testLiveDBusPush();
    }
    return foresttest::finish("cursor_env_test");
}
