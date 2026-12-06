// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "library/fileops/filejob.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <functional>
#include <sys/stat.h>
#include <unistd.h>

namespace {

using fileops::FileJob;
using fileops::Op;
using fileops::Resolution;

struct JobOutcome {
    QStringList failed;
    QStringList errors;
    bool cancelled = false;
    int conflicts = 0;
};

JobOutcome runJob(Op op, const QStringList &sources, const QString &destDir,
                  std::function<std::pair<Resolution, bool>(const QString &, const QString &)> onConflict = nullptr) {
    JobOutcome out;
    FileJob *job = FileJob::create(op, sources, destDir);
    QEventLoop loop;
    QObject::connect(job, &FileJob::conflict, &loop, [&](const QString &src, const QString &dst) {
        ++out.conflicts;
        if (onConflict) {
            auto [res, all] = onConflict(src, dst);
            job->resolveConflict(res, all);
        } else {
            job->resolveConflict(Resolution::Skip, false);
        }
    });
    QObject::connect(job, &FileJob::finished, &loop,
                     [&](const QStringList &failed, const QStringList &errors, bool cancelled) {
        out.failed = failed;
        out.errors = errors;
        out.cancelled = cancelled;
        loop.quit();
    });
    job->start();
    loop.exec();
    delete job;
    return out;
}

void writeBytes(const QString &path, const QByteArray &data) {
    EXPECT(QDir().mkpath(QFileInfo(path).absolutePath()), "mkpath for fileops fixture");
    QFile f(path);
    EXPECT(f.open(QIODevice::WriteOnly | QIODevice::Truncate), "open fileops fixture");
    EXPECT(f.write(data) == data.size(), "write fileops fixture");
}

QByteArray readBytes(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

mode_t fileMode(const QString &path) {
    struct stat st;
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
        return 0;
    return st.st_mode & 0777;
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);

    QTemporaryDir root;
    EXPECT(root.isValid(), "temp root dir created");

    // 1. Copy file preserving contents and executable permissions, leaving no temp siblings behind.
    {
        const QString srcDir = root.filePath("t1_src");
        const QString dstDir = root.filePath("t1_dst");
        QDir().mkpath(dstDir);
        const QString srcFile = srcDir + "/script.sh";
        writeBytes(srcFile, "#!/bin/sh\necho hi\n");
        ::chmod(QFile::encodeName(srcFile).constData(), 0750);

        const JobOutcome out = runJob(Op::Copy, {srcFile}, dstDir);
        EXPECT(out.failed.isEmpty() && out.errors.isEmpty() && !out.cancelled, "copy file succeeds");
        EXPECT(readBytes(dstDir + "/script.sh") == "#!/bin/sh\necho hi\n", "copied file contents match");
        EXPECT(fileMode(dstDir + "/script.sh") == 0750, "copied file permissions preserved");
        const QStringList entries = QDir(dstDir).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        EXPECT(entries == QStringList({"script.sh"}), "no leftover staging files in dstDir");
    }

    // 2. Atomic replace of existing file on Overwrite; Skip leaves original intact; Rename creates unique file.
    {
        const QString srcDir = root.filePath("t2_src");
        const QString dstDir = root.filePath("t2_dst");
        writeBytes(srcDir + "/doc.txt", "new-content");
        writeBytes(dstDir + "/doc.txt", "old-content");

        const JobOutcome skipOut = runJob(Op::Copy, {srcDir + "/doc.txt"}, dstDir,
            [](const QString &, const QString &) { return std::pair{Resolution::Skip, false}; });
        EXPECT(skipOut.conflicts == 1 && skipOut.failed.isEmpty(), "Skip resolves conflict cleanly");
        EXPECT(readBytes(dstDir + "/doc.txt") == "old-content", "Skip preserves original file");

        const JobOutcome renOut = runJob(Op::Copy, {srcDir + "/doc.txt"}, dstDir,
            [](const QString &, const QString &) { return std::pair{Resolution::Rename, false}; });
        EXPECT(renOut.conflicts == 1 && renOut.failed.isEmpty(), "Rename resolves conflict cleanly");
        EXPECT(readBytes(dstDir + "/doc.txt") == "old-content", "Rename keeps original file");
        EXPECT(QDir(dstDir).entryList(QDir::Files).size() == 2, "Rename creates second file");

        const JobOutcome ovOut = runJob(Op::Copy, {srcDir + "/doc.txt"}, dstDir,
            [](const QString &, const QString &) { return std::pair{Resolution::Overwrite, false}; });
        EXPECT(ovOut.conflicts == 1 && ovOut.failed.isEmpty(), "Overwrite succeeds");
        EXPECT(readBytes(dstDir + "/doc.txt") == "new-content", "Overwrite atomically swaps in new content");
    }

    // 3. NEVER replace a directory with a file, even when Overwrite + applyToAll was chosen earlier.
    {
        const QString srcDir = root.filePath("t3_src");
        const QString dstDir = root.filePath("t3_dst");
        writeBytes(srcDir + "/a_file", "new-a");
        writeBytes(srcDir + "/b_dir", "file-trying-to-clobber-dir");
        writeBytes(dstDir + "/a_file", "old-a");
        writeBytes(dstDir + "/b_dir/precious.txt", "must-survive");

        const JobOutcome out = runJob(Op::Copy, {srcDir + "/a_file", srcDir + "/b_dir"}, dstDir,
            [](const QString &, const QString &) { return std::pair{Resolution::Overwrite, true}; });
        // noOverwrite forces a second prompt for b_dir despite applyToAll, and Overwrite fails rather than deleting b_dir.
        EXPECT(out.conflicts == 2, "remembered Overwrite does not silently apply to file-over-dir");
        EXPECT(out.failed.contains(srcDir + "/b_dir"), "file-over-dir fails instead of deleting directory");
        EXPECT(QFileInfo(dstDir + "/b_dir").isDir(), "existing destination directory remains a directory");
        EXPECT(readBytes(dstDir + "/b_dir/precious.txt") == "must-survive", "contents inside directory survive intact");
    }

    // 4. ReplaceWithDir: copying or moving a folder over a regular file swaps atomically.
    {
        const QString srcDir = root.filePath("t4_src");
        const QString dstDir = root.filePath("t4_dst");
        writeBytes(srcDir + "/target/child.txt", "inside-folder");
        writeBytes(dstDir + "/target", "plain-file");

        const JobOutcome out = runJob(Op::Copy, {srcDir + "/target"}, dstDir,
            [](const QString &, const QString &) { return std::pair{Resolution::Overwrite, false}; });
        EXPECT(out.failed.isEmpty() && out.errors.isEmpty(), "folder replacing file succeeds");
        EXPECT(QFileInfo(dstDir + "/target").isDir(), "destination is now a directory");
        EXPECT(readBytes(dstDir + "/target/child.txt") == "inside-folder", "directory child exists after swap");
    }

    // 5. Symlink preservation (not dereferenced) and symlink-to-dir is not treated as a real dir.
    {
        const QString srcDir = root.filePath("t5_src");
        const QString dstDir = root.filePath("t5_dst");
        QDir().mkpath(srcDir + "/realdir");
        QDir().mkpath(dstDir);
        writeBytes(srcDir + "/realdir/data.txt", "hello");
        EXPECT(::symlink("realdir", QFile::encodeName(srcDir + "/link_to_dir").constData()) == 0,
            "create symlink to dir");
        EXPECT(::symlink("/nonexistent/dangling", QFile::encodeName(srcDir + "/dangling").constData()) == 0,
            "create dangling symlink");

        const JobOutcome out = runJob(Op::Copy, {srcDir + "/link_to_dir", srcDir + "/dangling"}, dstDir);
        EXPECT(out.failed.isEmpty() && out.errors.isEmpty(), "copy symlinks succeeds");
        const QFileInfo dstLink(dstDir + "/link_to_dir");
        const QFileInfo dstDangling(dstDir + "/dangling");
        EXPECT(dstLink.isSymLink() && dstLink.readSymLink() == "realdir", "dir symlink preserved as symlink");
        EXPECT(dstDangling.isSymLink() && dstDangling.readSymLink() == "/nonexistent/dangling",
            "dangling symlink preserved");

        // Deleting a symlink to a directory must NOT delete the target directory's contents.
        const JobOutcome delOut = runJob(Op::Delete, {dstDir + "/link_to_dir"}, QString());
        EXPECT(delOut.failed.isEmpty(), "delete symlink succeeds");
        EXPECT(!QFileInfo(dstDir + "/link_to_dir").isSymLink(), "symlink removed");
        EXPECT(readBytes(srcDir + "/realdir/data.txt") == "hello", "target directory untouched");
    }

    // 6. Copying/moving a folder into itself (isInside guard) fails cleanly.
    {
        const QString outer = root.filePath("t6_outer");
        const QString inner = outer + "/sub";
        QDir().mkpath(inner);
        const JobOutcome cpOut = runJob(Op::Copy, {outer}, inner);
        EXPECT(cpOut.failed.contains(outer), "copying folder into itself rejected");
        const JobOutcome mvOut = runJob(Op::Move, {outer}, inner);
        EXPECT(mvOut.failed.contains(outer), "moving folder into itself rejected");
    }

    // 7. Merging two folders preserves destination folder permissions.
    {
        const QString srcDir = root.filePath("t7_src");
        const QString dstDir = root.filePath("t7_dst");
        writeBytes(srcDir + "/folder/from_src.txt", "src");
        writeBytes(dstDir + "/folder/from_dst.txt", "dst");
        ::chmod(QFile::encodeName(srcDir + "/folder").constData(), 0700);
        ::chmod(QFile::encodeName(dstDir + "/folder").constData(), 0755);

        const JobOutcome out = runJob(Op::Copy, {srcDir + "/folder"}, dstDir,
            [](const QString &, const QString &) { return std::pair{Resolution::Overwrite, false}; });
        EXPECT(out.failed.isEmpty(), "folder merge succeeds");
        EXPECT(readBytes(dstDir + "/folder/from_src.txt") == "src", "merged file copied");
        EXPECT(readBytes(dstDir + "/folder/from_dst.txt") == "dst", "existing file kept");
        EXPECT(fileMode(dstDir + "/folder") == 0755, "merge preserves existing destination folder permissions");
    }

    return foresttest::finish("fileops");
}
