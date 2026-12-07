// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "services/services-app/crashrecovery/crashincident.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

namespace {

using namespace crashincident;

QString makePrivateTempDir(QTemporaryDir &dir)
{
    if (!dir.isValid())
        return {};
    const QByteArray encoded = QFile::encodeName(dir.path());
    if (chmod(encoded.constData(), 0700) != 0)
        return {};
    return dir.path();
}

bool writeFile(const QString &path, const QByteArray &content, mode_t mode = 0600)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (f.write(content) != content.size())
        return false;
    f.close();
    return chmod(QFile::encodeName(path).constData(), mode) == 0;
}

void testParseIncident()
{
    CrashIncident inc;
    const QByteArray sample =
        "timestamp=2026-12-07T15:30:00Z\n"
        "epoch=1796657400\n"
        "display=wayland-0\n"
        "supervisor_pid=4242\n"
        "signal=11\n"
        "exit_status=-1\n"
        "count=2\n"
        "future_key=ignored\n";
    EXPECT(parseIncident(sample, inc), "parses valid Biome crash incident");
    EXPECT(inc.timestamp == "2026-12-07T15:30:00Z", "timestamp matches");
    EXPECT(inc.epoch == 1796657400, "epoch matches");
    EXPECT(inc.display == "wayland-0", "display matches");
    EXPECT(inc.supervisorPid == 4242, "supervisor_pid matches");
    EXPECT(inc.signal == 11, "signal matches");
    EXPECT(inc.exitStatus == -1, "exit_status matches");
    EXPECT(inc.count == 2, "coalesced count matches");

    CrashIncident bad;
    EXPECT(!parseIncident("display=wayland-0\ncount=0\n", bad), "rejects zero count");
    EXPECT(!parseIncident("count=1\n", bad), "rejects missing display");
    EXPECT(!parseIncident("display=wayland-0\nnot_a_kv_line\ncount=1\n", bad), "rejects malformed line");
    EXPECT(!parseIncident("display=wayland-0\nsignal=-3\ncount=1\n", bad), "rejects negative signal");
}

void testAtomicClaimAndForeignDisplay()
{
    QTemporaryDir tmp;
    const QString runtimeDir = makePrivateTempDir(tmp);
    EXPECT(!runtimeDir.isEmpty(), "created private runtime dir");

    CrashIncident out;
    EXPECT(claimIncident(runtimeDir, "wayland-0", out) == ClaimResult::None,
           "missing marker returns None");

    const QString markerPath = runtimeDir + "/" + kIncidentFilename;
    const QByteArray payload =
        "timestamp=2026-12-07T15:30:00Z\n"
        "epoch=1796657400\n"
        "display=wayland-1\n"
        "supervisor_pid=9001\n"
        "signal=6\n"
        "exit_status=-1\n"
        "count=1\n";
    EXPECT(writeFile(markerPath, payload), "wrote foreign display marker");

    EXPECT(claimIncident(runtimeDir, "wayland-0", out) == ClaimResult::IgnoredForeignDisplay,
           "ignores marker belonging to another WAYLAND_DISPLAY");
    EXPECT(QFile::exists(markerPath), "foreign marker left intact on disk");

    EXPECT(claimIncident(runtimeDir, "wayland-1", out) == ClaimResult::Claimed,
           "claims marker matching WAYLAND_DISPLAY");
    EXPECT(out.display == "wayland-1" && out.signal == 6 && out.count == 1,
           "claimed marker fields match");
    EXPECT(!QFile::exists(markerPath), "original marker removed after atomic claim");

    const QStringList leftovers = QDir(runtimeDir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    EXPECT(leftovers.isEmpty(), "no temporary claimed files left behind");

    EXPECT(claimIncident(runtimeDir, "wayland-1", out) == ClaimResult::None,
           "second claim returns None");
}

void testSecurityGuards()
{
    QTemporaryDir tmp;
    const QString runtimeDir = makePrivateTempDir(tmp);
    EXPECT(!runtimeDir.isEmpty(), "created private runtime dir");

    // Symlink must never be followed or unlinked.
    const QString secretTarget = runtimeDir + "/secret.txt";
    EXPECT(writeFile(secretTarget, "display=wayland-0\ncount=1\n"), "wrote target file");
    const QString linkPath = runtimeDir + "/" + kIncidentFilename;
    EXPECT(symlink(QFile::encodeName(secretTarget).constData(), QFile::encodeName(linkPath).constData()) == 0,
           "created symlink marker");

    CrashIncident out;
    EXPECT(claimIncident(runtimeDir, "wayland-0", out) == ClaimResult::Invalid,
           "rejects symlink incident marker");
    EXPECT(QFile::exists(secretTarget), "symlink target untouched");
    QFile::remove(linkPath);

    // Oversized file rejected.
    EXPECT(writeFile(linkPath, QByteArray(5000, 'a')), "wrote oversized marker");
    EXPECT(claimIncident(runtimeDir, "wayland-0", out) == ClaimResult::Invalid,
           "rejects oversized marker");
    QFile::remove(linkPath);

    // Non-private runtime directory rejected.
    EXPECT(writeFile(linkPath, "display=wayland-0\ncount=1\n"), "wrote valid marker");
    EXPECT(chmod(QFile::encodeName(runtimeDir).constData(), 0755) == 0, "widened dir perms");
    EXPECT(claimIncident(runtimeDir, "wayland-0", out) == ClaimResult::Invalid,
           "rejects world-readable runtime directory");
    EXPECT(chmod(QFile::encodeName(runtimeDir).constData(), 0700) == 0, "restored dir perms");
}

void testLockerMarkerActive()
{
    QTemporaryDir tmp;
    const QString runtimeDir = makePrivateTempDir(tmp);
    EXPECT(!runtimeDir.isEmpty(), "created private runtime dir");

    EXPECT(!isLockerMarkerActive(runtimeDir, "42"), "absent locker marker is inactive");

    const QString lockPath = runtimeDir + "/" + kLockerMarkerFilename;
    EXPECT(writeFile(lockPath, "42"), "wrote locker marker");
    EXPECT(isLockerMarkerActive(runtimeDir, "42"), "matching session ID reports locked");
    EXPECT(!isLockerMarkerActive(runtimeDir, "99"), "different session ID reports unlocked");

    QFile::remove(lockPath);
    EXPECT(writeFile(lockPath, ""), "wrote empty-session locker marker");
    EXPECT(isLockerMarkerActive(runtimeDir, ""), "empty session ID matches empty marker");
    QFile::remove(lockPath);

    const QString target = runtimeDir + "/other";
    EXPECT(writeFile(target, "42"), "wrote symlink target");
    EXPECT(symlink(QFile::encodeName(target).constData(), QFile::encodeName(lockPath).constData()) == 0,
           "created symlink locker marker");
    EXPECT(!isLockerMarkerActive(runtimeDir, "42"), "symlink locker marker ignored");
}

void testFormatting()
{
    CrashIncident single;
    single.display = "wayland-0";
    single.signal = SIGSEGV;
    single.count = 1;
    EXPECT(formatSummary(single) == "Compositor recovered from a crash", "single crash summary");
    EXPECT(formatBody(single).contains("SIGSEGV"), "signal name included in body");

    CrashIncident multi;
    multi.display = "wayland-0";
    multi.signal = SIGABRT;
    multi.count = 2;
    EXPECT(formatSummary(multi) == "Compositor recovered from 2 crashes", "multi-crash summary");
    EXPECT(formatBody(multi).contains("2 crashes") && formatBody(multi).contains("SIGABRT"),
           "multi-crash body includes count and signal");

    CrashIncident exited;
    exited.display = "wayland-0";
    exited.signal = 0;
    exited.exitStatus = 1;
    exited.count = 1;
    EXPECT(formatBody(exited).contains("exit status 1"), "abnormal exit status formatted");
}

} // namespace

int main()
{
    testParseIncident();
    testAtomicClaimAndForeignDisplay();
    testSecurityGuards();
    testLockerMarkerActive();
    testFormatting();
    return foresttest::finish("crashrecovery_test");
}
