// SPDX-License-Identifier: LGPL-3.0-or-later

#include "filejob.h"
#include "fileops.h"
#include "transferlock.h"

#include <QAtomicInt>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSemaphore>
#include <QThread>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

namespace fileops {
namespace {

constexpr qint64 ChunkSize = 1 << 20;
constexpr QDir::Filters AllEntries = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;

bool isRealDir(const QFileInfo &fi) { return fi.isDir() && !fi.isSymLink(); }
bool entryExists(const QFileInfo &fi) { return fi.exists() || fi.isSymLink(); }

// Resolves symlinks in the parent only, so a symlink entry stays itself.
QString canonicalEntry(const QString &path)
{
    const QFileInfo fi(path);
    const QString parent = QFileInfo(fi.absolutePath()).canonicalFilePath();
    return parent.isEmpty() ? QDir::cleanPath(fi.absoluteFilePath()) : QDir(parent).filePath(fi.fileName());
}

// True if path is root itself or anything beneath it.
bool isInside(const QString &path, const QString &root)
{
    const QString p = canonicalEntry(path), r = canonicalEntry(root);
    return p == r || p.startsWith(r + QLatin1Char('/'));
}

// Same directory by inode, so symlinked and bind-mounted paths match too.
bool sameDir(const QString &a, const QString &b)
{
    struct stat sa, sb;
    return ::stat(QFile::encodeName(a).constData(), &sa) == 0
        && ::stat(QFile::encodeName(b).constData(), &sb) == 0
        && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

// Same directory entry (not merely a hardlink to the same file).
bool sameEntry(const QFileInfo &a, const QFileInfo &b)
{
    return a.fileName() == b.fileName() && sameDir(a.absolutePath(), b.absolutePath());
}

// Hidden sibling template for mkostemp/mkdtemp; keeps the temp on dst's filesystem.
QByteArray siblingTempTemplate(const QString &dst)
{
    const QFileInfo d(dst);
    // Cap the name prefix so the full component stays within NAME_MAX (255 bytes).
    QByteArray base = QFile::encodeName(d.fileName());
    if (base.size() > 200)
        base.truncate(200);
    return QFile::encodeName(d.absolutePath()) + "/." + base + ".XXXXXX";
}

void syncDir(const QString &dirPath)
{
    const int fd = ::open(QFile::encodeName(dirPath).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0) {
        (void)::fsync(fd);
        ::close(fd);
    }
}

void syncFsForPath(const QString &path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        (void)::syncfs(fd);
        ::close(fd);
    }
}

mode_t qtPermissionsToMode(QFileDevice::Permissions p)
{
    mode_t m = 0;
    if (p & QFileDevice::ReadOwner)  m |= S_IRUSR;
    if (p & QFileDevice::WriteOwner) m |= S_IWUSR;
    if (p & QFileDevice::ExeOwner)   m |= S_IXUSR;
    if (p & QFileDevice::ReadGroup)  m |= S_IRGRP;
    if (p & QFileDevice::WriteGroup) m |= S_IWGRP;
    if (p & QFileDevice::ExeGroup)   m |= S_IXGRP;
    if (p & QFileDevice::ReadOther)  m |= S_IROTH;
    if (p & QFileDevice::WriteOther) m |= S_IWOTH;
    if (p & QFileDevice::ExeOther)   m |= S_IXOTH;
    return m;
}

class QtFileJob : public FileJob
{
public:
    QtFileJob(Op op, const QStringList &sources, const QString &destDir)
        : FileJob(op), m_sources(sources), m_destDir(QDir::cleanPath(destDir)) {}

    ~QtFileJob() override
    {
        if (m_thread && m_thread->isRunning()) {
            cancel();
            m_thread->wait();
        }
    }

    void start() override
    {
        m_thread = QThread::create([this]{ run(); });
        m_thread->setParent(this);
        // Emitted from the GUI thread once the worker is done with all members.
        connect(m_thread, &QThread::finished, this, [this]{
            emit finished(m_failed, m_errors, m_cancel.loadRelaxed());
        });
        m_thread->start();
    }

    // Always releases: a spare count is harmless since ask() returns Cancel from now on.
    void cancel() override
    {
        m_cancel.storeRelaxed(1);
        m_reply.release();
    }

    void resolveConflict(Resolution resolution, bool applyToAll) override
    {
        m_answer = resolution;
        m_applyToAll = applyToAll;
        m_reply.release();
    }

private:
    enum Result { Ok, Partial, Failed }; // ordered by severity; Partial = skipped or cancelled
    enum class Plan {
        Write,          // dst does not exist
        Replace,        // dst is a non-folder to overwrite atomically with a non-folder
        ReplaceWithDir, // dst is a non-folder to swap atomically with a folder
        Merge,          // both src and dst are folders
        Skip,
        Fail,
        Done
    };

    void run()
    {
        mounts::TransferLock transferLock;
        QStringList lockPaths = m_sources;
        if ((op() == Op::Copy || op() == Op::Move) && !m_destDir.isEmpty())
            lockPaths << m_destDir;
        transferLock.holdForPaths(lockPaths);

        scan();
        emit progress(m_done, m_total, QString());
        for (const QString &src : m_sources) {
            if (cancelled())
                break;
            switch (op()) {
            case Op::Copy: copyTop(src); break;
            case Op::Move: moveTop(src); break;
            case Op::Delete: if (!removeEntry(src, true) && !cancelled()) m_failed << src; break;
            case Op::Trash: trashOne(src); break;
            }
        }

        // Flush destination filesystem before releasing the transfer lock so an immediate eject sees durable data.
        if (m_wroteToDest && !m_destDir.isEmpty())
            syncFsForPath(m_destDir);
    }

    bool cancelled() const { return m_cancel.loadRelaxed(); }

    Result fail(const QString &path, const QString &why)
    {
        m_errors << QStringLiteral("%1: %2").arg(path, why);
        return Failed;
    }

    void report(const QString &current)
    {
        if (m_tick.isValid() && m_tick.elapsed() < 100)
            return;
        m_tick.start();
        emit progress(m_done, m_total, current);
    }

    void scan()
    {
        for (const QString &src : m_sources) {
            if (cancelled())
                return;
            switch (op()) {
            case Op::Copy: m_total += treeSize(src, false); break;
            case Op::Move: if (!sameDevice(src, m_destDir)) m_total += treeSize(src, false); break;
            case Op::Delete: m_total += treeSize(src, true); break;
            case Op::Trash: m_total += 1; break;
            }
        }
    }

    // Bytes of regular files, or entry count, without following symlinks.
    qint64 treeSize(const QString &path, bool countItems) const
    {
        const QFileInfo fi(path);
        if (!isRealDir(fi))
            return countItems ? 1 : (fi.isFile() && !fi.isSymLink() ? fi.size() : 0);
        qint64 n = countItems ? 1 : 0;
        QDirIterator it(path, AllEntries, QDirIterator::Subdirectories);
        while (it.hasNext() && !cancelled()) {
            const QFileInfo c = it.nextFileInfo();
            n += countItems ? 1 : (c.isFile() && !c.isSymLink() ? c.size() : 0);
        }
        return n;
    }

    // noOverwrite: a remembered Overwrite doesn't apply, so the user is asked again.
    Resolution ask(const QString &src, const QString &dst, bool noOverwrite)
    {
        if (m_remembered && !(noOverwrite && *m_remembered == Resolution::Overwrite))
            return *m_remembered;
        if (cancelled())
            return Resolution::Cancel;
        emit conflict(src, dst);
        m_reply.acquire();
        if (cancelled())
            return Resolution::Cancel;
        if (m_applyToAll)
            m_remembered = m_answer;
        return m_answer;
    }

    // Settles an existing dst: may pick a new name (Rename) or ask to replace it (Overwrite).
    Plan prepareDest(const QString &src, QString &dst, bool srcIsDir)
    {
        const QFileInfo d(dst);
        if (!entryExists(d))
            return Plan::Write;
        // dst is src under another path: Overwrite would delete the source.
        if (sameEntry(QFileInfo(src), d)) {
            if (op() == Op::Move)
                return Plan::Done;
            dst = uniquePath(d.absolutePath(), d.fileName(), QStringLiteral("copy"));
            return Plan::Write;
        }
        if (isInside(src, dst)) {
            fail(src, QStringLiteral("would replace a folder containing it"));
            return Plan::Fail;
        }
        // Never replace a folder with a non-folder: that would delete its whole tree.
        const bool dstIsFolder = isRealDir(d);
        switch (ask(src, dst, dstIsFolder && !srcIsDir)) {
        case Resolution::Skip:
            return Plan::Skip;
        case Resolution::Cancel:
            m_cancel.storeRelaxed(1);
            return Plan::Skip;
        case Resolution::Rename:
            dst = uniquePath(d.absolutePath(), d.fileName(), QString());
            return Plan::Write;
        case Resolution::Overwrite:
            if (dstIsFolder) {
                if (srcIsDir)
                    return Plan::Merge;
                fail(src, QStringLiteral("a folder with the same name already exists"));
                return Plan::Fail;
            }
            if (srcIsDir)
                return Plan::ReplaceWithDir;
            return Plan::Replace;
        }
        return Plan::Fail;
    }

    void copyTop(const QString &src)
    {
        const QFileInfo fi(src);
        QString dst = m_destDir + QLatin1Char('/') + fi.fileName();
        Result r;
        if (!entryExists(fi))
            r = fail(src, QStringLiteral("no longer exists"));
        else if (sameDir(fi.absolutePath(), m_destDir))
            r = copyEntry(src, uniquePath(m_destDir, fi.fileName(), QStringLiteral("copy")));
        else if (isRealDir(fi) && isInside(m_destDir, src))
            r = fail(src, QStringLiteral("can't copy a folder into itself"));
        else
            r = copyEntry(src, dst);
        if (r == Failed)
            m_failed << src;
    }

    Result copyEntry(const QString &src, QString dst, bool insideStagedDir = false)
    {
        if (cancelled())
            return Partial;
        const QFileInfo fi(src);
        switch (prepareDest(src, dst, isRealDir(fi))) {
        case Plan::Skip: return Partial;
        case Plan::Fail: return Failed;
        case Plan::Done: return Ok;
        case Plan::Write: return copyPrepared(src, dst, Plan::Write, insideStagedDir);
        case Plan::Merge: return copyPrepared(src, dst, Plan::Merge, insideStagedDir);
        case Plan::Replace: return copyPrepared(src, dst, Plan::Replace, insideStagedDir);
        case Plan::ReplaceWithDir: return copyPrepared(src, dst, Plan::ReplaceWithDir, insideStagedDir);
        }
        return Failed;
    }

    // dst is settled; Replace / ReplaceWithDir swap a staged temp into dst only on success.
    Result copyPrepared(const QString &src, const QString &dst, Plan plan, bool insideStagedDir = false)
    {
        const QFileInfo fi(src);
        if (fi.isSymLink())
            return copySymlink(fi, dst, plan == Plan::Replace);
        if (fi.isDir())
            return copyDir(src, dst, fi, plan, insideStagedDir);
        if (!fi.isFile())
            return fail(src, QStringLiteral("special files can't be copied"));
        return copyFile(src, dst, fi, plan == Plan::Replace);
    }

    // Stages a symlink in a mkdtemp sibling dir, then commits it into dst.
    Result copySymlink(const QFileInfo &fi, const QString &dst, bool replace)
    {
        QByteArray tmpl = siblingTempTemplate(dst);
        if (!::mkdtemp(tmpl.data()))
            return fail(dst, QString::fromLocal8Bit(std::strerror(errno)));
        const QByteArray linkPath = tmpl + "/link";
        const QByteArray target = QFile::encodeName(fi.readSymLink());
        if (::symlink(target.constData(), linkPath.constData()) != 0) {
            const QString why = QString::fromLocal8Bit(std::strerror(errno));
            ::rmdir(tmpl.constData());
            return fail(dst, why);
        }
        const Result r = commitStaged(linkPath, dst, replace);
        ::rmdir(tmpl.constData());
        if (r == Ok)
            m_wroteToDest = true;
        return r;
    }

    Result commitStaged(const QByteArray &tmp, const QString &dst, bool replace)
    {
        const QByteArray d = QFile::encodeName(dst);
        int rc = 0;
        if (replace) {
            rc = ::rename(tmp.constData(), d.constData());
        } else {
            rc = ::renameat2(AT_FDCWD, tmp.constData(), AT_FDCWD, d.constData(), RENAME_NOREPLACE);
            if (rc != 0 && (errno == EINVAL || errno == ENOSYS))
                rc = ::rename(tmp.constData(), d.constData());
        }
        if (rc == 0) {
            syncDir(QFileInfo(dst).absolutePath());
            return Ok;
        }
        const QString why = QString::fromLocal8Bit(std::strerror(errno));
        ::unlink(tmp.constData());
        return fail(dst, why);
    }

    // Atomically swaps a directory into dst (currently a non-directory) via RENAME_EXCHANGE,
    // then removes the old non-directory now sitting at dirPath.
    Result swapDirOverFile(const QString &dirPath, const QString &dst)
    {
        const QByteArray s = QFile::encodeName(dirPath), d = QFile::encodeName(dst);
        if (::renameat2(AT_FDCWD, s.constData(), AT_FDCWD, d.constData(), RENAME_EXCHANGE) == 0) {
            syncDir(QFileInfo(dst).absolutePath());
            m_wroteToDest = true;
            if (::unlink(s.constData()) != 0 && errno != ENOENT)
                return fail(dirPath, QString::fromLocal8Bit(std::strerror(errno)));
            return Ok;
        }
        if (errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP) {
            // Filesystem lacks RENAME_EXCHANGE (e.g. FAT/FUSE): move the old file aside so it can be restored on failure.
            QByteArray backup = siblingTempTemplate(dst);
            const int bfd = ::mkostemp(backup.data(), O_CLOEXEC);
            if (bfd < 0)
                return fail(dst, QString::fromLocal8Bit(std::strerror(errno)));
            ::close(bfd);
            if (::rename(d.constData(), backup.constData()) != 0) {
                const QString why = QString::fromLocal8Bit(std::strerror(errno));
                ::unlink(backup.constData());
                return fail(dst, why);
            }
            if (::rename(s.constData(), d.constData()) != 0) {
                const QString why = QString::fromLocal8Bit(std::strerror(errno));
                (void)::rename(backup.constData(), d.constData());
                return fail(dst, why);
            }
            syncDir(QFileInfo(dst).absolutePath());
            ::unlink(backup.constData());
            m_wroteToDest = true;
            return Ok;
        }
        return fail(dst, QString::fromLocal8Bit(std::strerror(errno)));
    }

    // Copies src directory into dst. Stages new or file-replacing directories in a
    // mkdtemp sibling so partial trees never appear at dst, then commits or swaps atomically.
    Result copyDir(const QString &src, const QString &dst, const QFileInfo &fi, Plan plan, bool insideStagedDir)
    {
        const bool stageDir = (plan == Plan::ReplaceWithDir) || (plan == Plan::Write && !insideStagedDir);
        if (!stageDir) {
            if (plan == Plan::Write && ::mkdir(QFile::encodeName(dst).constData(), 0700) != 0)
                return fail(dst, QString::fromLocal8Bit(std::strerror(errno)));
            if (plan == Plan::Write)
                m_wroteToDest = true;
            Result r = copyDirChildren(src, dst, insideStagedDir);
            if (plan == Plan::Write) {
                QFile::setPermissions(dst, fi.permissions());
                syncDir(dst);
            }
            return r;
        }

        QByteArray tmpl = siblingTempTemplate(dst);
        if (!::mkdtemp(tmpl.data()))
            return fail(dst, QString::fromLocal8Bit(std::strerror(errno)));
        const QString staged = QFile::decodeName(tmpl);
        Result r = copyDirChildren(src, staged, true);
        if (r != Ok) {
            cleanupTree(staged);
            return r;
        }
        // After the children, so a read-only source folder doesn't block them.
        QFile::setPermissions(staged, fi.permissions());
        syncDir(staged);
        if (plan == Plan::ReplaceWithDir) {
            const Result swapResult = swapDirOverFile(staged, dst);
            if (swapResult != Ok && isRealDir(QFileInfo(staged)))
                cleanupTree(staged);
            return swapResult;
        }
        const Result commitResult = commitStagedDir(tmpl, dst);
        if (commitResult != Ok)
            cleanupTree(staged);
        else
            m_wroteToDest = true;
        return commitResult;
    }

    Result commitStagedDir(const QByteArray &tmp, const QString &dst)
    {
        const QByteArray d = QFile::encodeName(dst);
        int rc = ::renameat2(AT_FDCWD, tmp.constData(), AT_FDCWD, d.constData(), RENAME_NOREPLACE);
        if (rc != 0 && (errno == EINVAL || errno == ENOSYS))
            rc = ::rename(tmp.constData(), d.constData());
        if (rc == 0) {
            syncDir(QFileInfo(dst).absolutePath());
            return Ok;
        }
        return fail(dst, QString::fromLocal8Bit(std::strerror(errno)));
    }

    Result copyDirChildren(const QString &src, const QString &dst, bool insideStagedDir)
    {
        Result r = Ok;
        for (const QString &name : QDir(src).entryList(AllEntries)) {
            if (cancelled())
                return Partial;
            r = std::max(r, copyEntry(src + QLatin1Char('/') + name, dst + QLatin1Char('/') + name, insideStagedDir));
        }
        return r;
    }

    // Best-effort cleanup of a staged temp directory (including read-only subdirs) without polluting m_errors.
    static void cleanupTree(const QString &path)
    {
        const QByteArray enc = QFile::encodeName(path);
        const QFileInfo fi(path);
        if (isRealDir(fi)) {
            (void)::chmod(enc.constData(), 0700);
            for (const QString &name : QDir(path).entryList(AllEntries))
                cleanupTree(path + QLatin1Char('/') + name);
            ::rmdir(enc.constData());
        } else {
            ::unlink(enc.constData());
        }
    }

    Result copyFile(const QString &src, const QString &finalDst, const QFileInfo &fi, bool replace)
    {
        QFile in(src);
        if (!in.open(QIODevice::ReadOnly))
            return fail(src, in.errorString());

        // Stage every copy via mkostemp (0600, O_CLOEXEC) so partial writes are never visible at finalDst.
        QByteArray tmpl = siblingTempTemplate(finalDst);
        const int fd = ::mkostemp(tmpl.data(), O_CLOEXEC);
        if (fd < 0)
            return fail(finalDst, QString::fromLocal8Bit(std::strerror(errno)));
        const QString staged = QFile::decodeName(tmpl);

        QFile out;
        out.setFileName(staged);
        if (!out.open(fd, QIODevice::WriteOnly | QIODevice::Unbuffered, QFileDevice::AutoCloseHandle)) {
            ::close(fd);
            ::unlink(tmpl.constData());
            return fail(finalDst, out.errorString());
        }

        QByteArray buf(ChunkSize, Qt::Uninitialized);
        for (;;) {
            if (cancelled()) {
                out.close();
                ::unlink(tmpl.constData());
                return Partial;
            }
            const qint64 n = in.read(buf.data(), buf.size());
            if (n == 0)
                break;
            if (n < 0) {
                out.close();
                ::unlink(tmpl.constData());
                return fail(src, in.errorString());
            }
            if (out.write(buf.constData(), n) != n) {
                const QString why = out.errorString();
                out.close();
                ::unlink(tmpl.constData());
                return fail(finalDst, why);
            }
            m_done += n;
            report(fi.fileName());
        }

        // Flush data to storage before exposing the file at finalDst; ignore EINVAL/EROFS on special filesystems.
        if (::fdatasync(fd) != 0 && errno != EINVAL && errno != EROFS) {
            const QString why = QString::fromLocal8Bit(std::strerror(errno));
            out.close();
            ::unlink(tmpl.constData());
            return fail(finalDst, why);
        }
        (void)::fchmod(fd, qtPermissionsToMode(fi.permissions()));
        out.setFileTime(fi.lastModified(), QFileDevice::FileModificationTime);
        out.close();

        const Result r = commitStaged(tmpl, finalDst, replace);
        if (r == Ok)
            m_wroteToDest = true;
        return r;
    }

    void moveTop(const QString &src)
    {
        const QFileInfo fi(src);
        Result r;
        if (!entryExists(fi))
            r = fail(src, QStringLiteral("no longer exists"));
        else if (sameDir(fi.absolutePath(), m_destDir))
            return; // already there
        else if (isRealDir(fi) && isInside(m_destDir, src))
            r = fail(src, QStringLiteral("can't move a folder into itself"));
        else
            r = moveEntry(src, m_destDir + QLatin1Char('/') + fi.fileName());
        if (r == Failed)
            m_failed << src;
    }

    Result moveEntry(const QString &src, QString dst)
    {
        if (cancelled())
            return Partial;
        const QFileInfo fi(src);
        const Plan plan = prepareDest(src, dst, isRealDir(fi));
        switch (plan) {
        case Plan::Skip: return Partial;
        case Plan::Fail: return Failed;
        case Plan::Done: return Ok;
        case Plan::Write: case Plan::Replace: case Plan::ReplaceWithDir: break;
        case Plan::Merge: {
            Result r = Ok;
            for (const QString &name : QDir(src).entryList(AllEntries)) {
                if (cancelled())
                    return Partial;
                r = std::max(r, moveEntry(src + QLatin1Char('/') + name, dst + QLatin1Char('/') + name));
            }
            if (r == Ok && !QDir().rmdir(src))
                return fail(src, QStringLiteral("couldn't remove folder"));
            return r;
        }
        }

        // QDir::rename hides errno, and QFile::rename silently falls back to an uncancellable copy.
        const QByteArray s = QFile::encodeName(src), d = QFile::encodeName(dst);
        int rc = 0;
        if (plan == Plan::ReplaceWithDir) {
            // Same-FS atomic swap of a folder over a non-folder; cross-FS returns EXDEV below.
            rc = ::renameat2(AT_FDCWD, s.constData(), AT_FDCWD, d.constData(), RENAME_EXCHANGE);
            if (rc == 0) {
                syncDir(QFileInfo(dst).absolutePath());
                m_wroteToDest = true;
                if (::unlink(s.constData()) != 0 && errno != ENOENT)
                    return fail(src, QString::fromLocal8Bit(std::strerror(errno)));
                report(fi.fileName());
                return Ok;
            }
            if (errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP) {
                // Filesystem lacks RENAME_EXCHANGE: if same device, swap via a backup sibling.
                if (sameDevice(src, QFileInfo(dst).absolutePath())) {
                    const Result r = swapDirOverFile(src, dst);
                    if (r == Ok)
                        report(fi.fileName());
                    return r;
                }
                errno = EXDEV;
            }
        } else if (plan == Plan::Replace) {
            rc = ::rename(s.constData(), d.constData()); // atomic over the old file
        } else {
            rc = ::renameat2(AT_FDCWD, s.constData(), AT_FDCWD, d.constData(), RENAME_NOREPLACE);
            if (rc != 0 && (errno == EINVAL || errno == ENOSYS))
                rc = ::rename(s.constData(), d.constData());
        }
        if (rc == 0) {
            m_wroteToDest = true;
            report(fi.fileName());
            return Ok;
        }
        if (errno != EXDEV)
            return fail(src, QString::fromLocal8Bit(std::strerror(errno)));

        const Result r = copyPrepared(src, dst, plan);
        if (r != Ok)
            return r;
        if (removeEntry(src, false))
            return Ok;
        return cancelled() ? Partial : Failed;
    }

    // Recursive delete without following symlinks; reports its own errors.
    bool removeEntry(const QString &path, bool countProgress)
    {
        if (cancelled())
            return false;
        const QFileInfo fi(path);
        if (isRealDir(fi)) {
            bool ok = true;
            for (const QString &name : QDir(path).entryList(AllEntries))
                ok = removeEntry(path + QLatin1Char('/') + name, countProgress) && ok;
            if (!ok)
                return false;
            if (!QDir().rmdir(path)) {
                fail(path, QStringLiteral("couldn't remove folder"));
                return false;
            }
        } else {
            QFile f(path);
            if (!f.remove()) {
                fail(path, f.errorString());
                return false;
            }
        }
        if (countProgress) {
            ++m_done;
            report(fi.fileName());
        }
        return true;
    }

    void trashOne(const QString &path)
    {
        // No error message: the UI offers a permanent delete for m_failed instead.
        if (!QFile::moveToTrash(path))
            m_failed << path;
        ++m_done;
        report(QFileInfo(path).fileName());
    }

    const QStringList m_sources;
    const QString m_destDir;
    QThread *m_thread = nullptr;

    // Worker-thread state; read by the GUI thread only after QThread::finished.
    QStringList m_failed, m_errors;
    qint64 m_done = 0, m_total = 0;
    QElapsedTimer m_tick;
    std::optional<Resolution> m_remembered;
    bool m_wroteToDest = false;

    QAtomicInt m_cancel;
    QSemaphore m_reply;
    Resolution m_answer = Resolution::Cancel; // handed over via m_reply
    bool m_applyToAll = false;
};

}

FileJob *FileJob::create(Op op, const QStringList &sources, const QString &destDir)
{
    return new QtFileJob(op, sources, destDir);
}

}
