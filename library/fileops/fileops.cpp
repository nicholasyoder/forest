// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fileops.h"
#include "filejob.h"
#include "transferlock.h"

#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

namespace fileops {
namespace {

const QString GnomeFormat = QStringLiteral("x-special/gnome-copied-files");
const QString KdeCutFormat = QStringLiteral("application/x-kde-cutselection");

QString itemsText(const QStringList &paths)
{
    return paths.size() == 1 ? QStringLiteral("“%1”").arg(QFileInfo(paths.first()).fileName())
                             : QStringLiteral("%1 items").arg(paths.size());
}

QMessageBox *askConflict(FileJob *job, const QString &src, const QString &dst)
{
    const QFileInfo s(src), d(dst);
    const bool srcFolder = s.isDir() && !s.isSymLink(), dstFolder = d.isDir() && !d.isSymLink();
    const bool merge = srcFolder && dstFolder;
    // The job never replaces a folder with a file, so don't offer it.
    const bool canReplace = srcFolder || !dstFolder;

    auto *box = new QMessageBox(QMessageBox::Question,
                                dstFolder ? QStringLiteral("Folder already exists") : QStringLiteral("File already exists"),
                                QStringLiteral("“%1” already exists in “%2”.").arg(d.fileName(), d.absolutePath()));
    box->setInformativeText(merge ? QStringLiteral("Merge the folders, replacing files with the same name?")
                            : canReplace ? QStringLiteral("Replace it?")
                                         : QStringLiteral("A folder can't be replaced by a file."));
    QAbstractButton *overwrite = canReplace
        ? box->addButton(merge ? QStringLiteral("Merge") : QStringLiteral("Replace"), QMessageBox::DestructiveRole)
        : nullptr;
    QAbstractButton *rename = box->addButton(QStringLiteral("Keep both"), QMessageBox::AcceptRole);
    QAbstractButton *skip = box->addButton(QStringLiteral("Skip"), QMessageBox::RejectRole);
    box->addButton(QMessageBox::Cancel);
    box->setDefaultButton(qobject_cast<QPushButton *>(rename));
    box->setCheckBox(new QCheckBox(QStringLiteral("Apply to all")));
    box->setAttribute(Qt::WA_DeleteOnClose);

    QPointer<FileJob> guard(job);
    QObject::connect(job, &QObject::destroyed, box, &QObject::deleteLater);
    // finished, not buttonClicked: also fires for Esc / window close (clickedButton() is then Cancel).
    QObject::connect(box, &QDialog::finished, box, [=]{
        if (!guard)
            return;
        QAbstractButton *b = box->clickedButton();
        const Resolution r = overwrite && b == overwrite ? Resolution::Overwrite
                           : b == rename ? Resolution::Rename
                           : b == skip ? Resolution::Skip
                           : Resolution::Cancel;
        guard->resolveConflict(r, box->checkBox()->isChecked());
    });
    box->open();
    return box;
}

// Progress window appears only after 500 ms of work, not counting time spent in conflict prompts.
void run(FileJob *job, const QString &title, const QString &errorText,
         std::function<void(const QStringList &failed, bool cancelled)> onFinished = {})
{
    auto *dlg = new QDialog;
    job->setParent(dlg);
    dlg->setWindowTitle(title);
    dlg->setMinimumWidth(400);

    auto *label = new QLabel;
    label->setTextFormat(Qt::PlainText);
    auto *bar = new QProgressBar;
    bar->setRange(0, 0);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *layout = new QVBoxLayout(dlg);
    layout->addWidget(label);
    layout->addWidget(bar);
    layout->addWidget(buttons);

    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    QObject::connect(dlg, &QDialog::rejected, job, &FileJob::cancel);
    QObject::connect(job, &FileJob::progress, dlg, [label, bar](qint64 done, qint64 total, const QString &current){
        label->setText(current);
        if (total > 0) {
            bar->setRange(0, 1000);
            bar->setValue(int(std::min(done, total) * 1000 / total));
        }
    });
    auto *showTimer = new QTimer(dlg);
    showTimer->setSingleShot(true);
    showTimer->setInterval(500);
    QObject::connect(showTimer, &QTimer::timeout, dlg, &QWidget::show);

    QObject::connect(job, &FileJob::conflict, dlg, [job, showTimer](const QString &src, const QString &dst){
        QMessageBox *box = askConflict(job, src, dst);
        if (showTimer->isActive()) {
            showTimer->stop();
            QObject::connect(box, &QDialog::finished, showTimer, qOverload<>(&QTimer::start));
        }
    });
    QObject::connect(job, &FileJob::finished, dlg,
                     [dlg, errorText, onFinished](const QStringList &failed, const QStringList &errors, bool cancelled){
        dlg->hide();
        dlg->deleteLater();
        if (!errors.isEmpty())
            showErrors(errorText, errors);
        if (onFinished)
            onFinished(failed, cancelled);
    });
    showTimer->start();
    job->start();
}

void startMove(const QStringList &sources, const QString &destDir,
               std::function<void(const QStringList &, bool)> onFinished = {})
{
    run(FileJob::create(Op::Move, sources, destDir), QStringLiteral("Moving files"),
        QStringLiteral("Some items couldn't be moved."), std::move(onFinished));
}

// Identifies a clipboard selection, to tell whether it was replaced meanwhile.
QByteArray clipboardStamp()
{
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    return data ? data->data(GnomeFormat) + '\0' + data->data(QStringLiteral("text/uri-list")) : QByteArray();
}

void startDelete(const QStringList &paths)
{
    run(FileJob::create(Op::Delete, paths), QStringLiteral("Deleting files"),
        QStringLiteral("Some items couldn't be deleted."));
}

void confirmDelete(const QStringList &paths, const QString &text)
{
    auto *box = new QMessageBox(QMessageBox::Warning, QStringLiteral("Delete permanently"), text);
    box->setInformativeText(QStringLiteral("This can't be undone."));
    QAbstractButton *del = box->addButton(QStringLiteral("Delete"), QMessageBox::DestructiveRole);
    box->addButton(QMessageBox::Cancel);
    box->setDefaultButton(QMessageBox::Cancel);
    box->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(box, &QDialog::finished, box, [box, del, paths]{
        if (box->clickedButton() == del)
            startDelete(paths);
    });
    box->open();
}

}

void copy(const QStringList &sources, const QString &destDir)
{
    run(FileJob::create(Op::Copy, sources, destDir), QStringLiteral("Copying files"),
        QStringLiteral("Some items couldn't be copied."));
}

void move(const QStringList &sources, const QString &destDir)
{
    startMove(sources, destDir);
}

void trash(const QStringList &paths)
{
    run(FileJob::create(Op::Trash, paths), QStringLiteral("Moving to trash"),
        QStringLiteral("Some items couldn't be moved to the trash."), [](const QStringList &failed, bool cancelled){
        if (!failed.isEmpty() && !cancelled)
            confirmDelete(failed, QStringLiteral("%1 can't be moved to the trash. Delete permanently?").arg(itemsText(failed)));
    });
}

void remove(const QStringList &paths)
{
    if (!paths.isEmpty())
        confirmDelete(paths, QStringLiteral("Permanently delete %1?").arg(itemsText(paths)));
}

void setClipboard(const QStringList &paths, bool cut)
{
    QList<QUrl> urls;
    QByteArray gnome = cut ? "cut" : "copy";
    for (const QString &path : paths) {
        urls << QUrl::fromLocalFile(path);
        gnome += '\n' + urls.last().toEncoded();
    }
    auto *data = new QMimeData;
    data->setUrls(urls);
    data->setData(GnomeFormat, gnome);
    if (cut)
        data->setData(KdeCutFormat, "1");
    QGuiApplication::clipboard()->setMimeData(data);
}

void paste(const QString &destDir)
{
    QClipboard *clipboard = QGuiApplication::clipboard();
    const QMimeData *data = clipboard->mimeData();
    if (!data)
        return;

    QStringList paths;
    bool cut = false;
    if (data->hasFormat(GnomeFormat)) {
        QList<QByteArray> lines = data->data(GnomeFormat).split('\n');
        cut = lines.takeFirst().trimmed() == "cut";
        for (const QByteArray &line : lines) {
            const QUrl url = QUrl::fromEncoded(line.trimmed());
            if (url.isLocalFile())
                paths << url.toLocalFile();
        }
    } else if (data->hasUrls()) {
        paths = localPaths(data->urls());
        cut = data->data(KdeCutFormat).startsWith('1');
    }
    if (paths.isEmpty())
        return;

    if (cut) {
        // Keep the cut selection if anything failed, so the paste can be retried.
        startMove(paths, destDir, [stamp = clipboardStamp()](const QStringList &failed, bool cancelled){
            if (failed.isEmpty() && !cancelled && clipboardStamp() == stamp)
                QGuiApplication::clipboard()->clear();
        });
    } else {
        copy(paths, destDir);
    }
}

Qt::DropAction dropAction(const QStringList &sources, const QString &destDir,
                          Qt::KeyboardModifiers modifiers, Qt::DropActions allowed)
{
    Qt::DropAction action;
    if (modifiers & Qt::ControlModifier)
        action = Qt::CopyAction;
    else if (modifiers & Qt::ShiftModifier)
        action = Qt::MoveAction;
    else
        action = std::all_of(sources.begin(), sources.end(), [&](const QString &s){ return sameDevice(s, destDir); })
                 ? Qt::MoveAction : Qt::CopyAction;

    if (allowed & action)
        return action;
    const Qt::DropAction other = action == Qt::CopyAction ? Qt::MoveAction : Qt::CopyAction;
    return allowed & other ? other : Qt::IgnoreAction;
}

QStringList localPaths(const QList<QUrl> &urls)
{
    QStringList paths;
    for (const QUrl &url : urls) {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }
    return paths;
}

bool sameDevice(const QString &path, const QString &dir)
{
    struct stat a, b;
    return ::lstat(QFile::encodeName(path).constData(), &a) == 0
        && ::stat(QFile::encodeName(dir).constData(), &b) == 0
        && a.st_dev == b.st_dev;
}

QString uniquePath(const QString &dir, const QString &name, const QString &tag)
{
    QString base = name, ext;
    const QFileInfo fi(dir + QLatin1Char('/') + name);
    if (!fi.isDir() || fi.isSymLink()) {
        static const QRegularExpression suffix(QStringLiteral("(\\.tar)?\\.[^.]+$"));
        const QRegularExpressionMatch m = suffix.match(name);
        if (m.hasMatch() && m.capturedStart() > 0) {
            base = name.left(m.capturedStart());
            ext = m.captured();
        }
    }
    for (int n = 1;; ++n) {
        const QString label = tag.isEmpty() ? QString::number(n + 1)
                            : n == 1 ? tag : QStringLiteral("%1 %2").arg(tag).arg(n);
        const QString candidate = QStringLiteral("%1/%2 (%3)%4").arg(dir, base, label, ext);
        const QFileInfo c(candidate);
        if (!c.exists() && !c.isSymLink())
            return candidate;
    }
}

bool installLauncher(const QString &src, const QString &destDir)
{
    mounts::TransferLock lock;
    lock.holdForPaths({src, destDir});

    const QString fileName = QFileInfo(src).fileName();
    QString dest = destDir + QLatin1Char('/') + fileName;
    if (QFileInfo::exists(dest) || QFileInfo(dest).isSymLink())
        dest = uniquePath(destDir, fileName, QStringLiteral("copy"));

    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) {
        showErrors(QStringLiteral("Couldn't add the launcher to the desktop."),
                   {src + QStringLiteral(": ") + in.errorString()});
        return false;
    }

    QByteArray base = QFile::encodeName(QFileInfo(dest).fileName());
    if (base.size() > 200)
        base.truncate(200);
    QByteArray tmpl = QFile::encodeName(destDir) + "/." + base + ".XXXXXX";
    const int fd = ::mkostemp(tmpl.data(), O_CLOEXEC);
    if (fd < 0) {
        showErrors(QStringLiteral("Couldn't add the launcher to the desktop."),
                   {dest + QStringLiteral(": ") + QString::fromLocal8Bit(std::strerror(errno))});
        return false;
    }

    const QByteArray bytes = in.readAll();
    if (in.error() != QFileDevice::NoError) {
        ::close(fd);
        ::unlink(tmpl.constData());
        showErrors(QStringLiteral("Couldn't add the launcher to the desktop."),
                   {src + QStringLiteral(": ") + in.errorString()});
        return false;
    }

    qint64 written = 0;
    while (written < bytes.size()) {
        const ssize_t n = ::write(fd, bytes.constData() + written, size_t(bytes.size() - written));
        if (n < 0) {
            if (errno == EINTR)
                continue;
            const QString why = QString::fromLocal8Bit(std::strerror(errno));
            ::close(fd);
            ::unlink(tmpl.constData());
            showErrors(QStringLiteral("Couldn't add the launcher to the desktop."),
                       {dest + QStringLiteral(": ") + why});
            return false;
        }
        written += n;
    }

    if (::fdatasync(fd) != 0 && errno != EINVAL && errno != EROFS) {
        const QString why = QString::fromLocal8Bit(std::strerror(errno));
        ::close(fd);
        ::unlink(tmpl.constData());
        showErrors(QStringLiteral("Couldn't add the launcher to the desktop."),
                   {dest + QStringLiteral(": ") + why});
        return false;
    }

    struct stat srcSt {};
    const mode_t mode = (::stat(QFile::encodeName(src).constData(), &srcSt) == 0 ? (srcSt.st_mode & 0777) : 0644) | S_IXUSR;
    (void)::fchmod(fd, mode);
    ::close(fd);

    const QByteArray dstEnc = QFile::encodeName(dest);
    int rc = ::renameat2(AT_FDCWD, tmpl.constData(), AT_FDCWD, dstEnc.constData(), RENAME_NOREPLACE);
    if (rc != 0 && (errno == EINVAL || errno == ENOSYS))
        rc = ::rename(tmpl.constData(), dstEnc.constData());
    if (rc != 0) {
        const QString why = QString::fromLocal8Bit(std::strerror(errno));
        ::unlink(tmpl.constData());
        showErrors(QStringLiteral("Couldn't add the launcher to the desktop."),
                   {dest + QStringLiteral(": ") + why});
        return false;
    }
    const int dirFd = ::open(QFile::encodeName(destDir).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dirFd >= 0) {
        (void)::fsync(dirFd);
        ::close(dirFd);
    }
    return true;
}

void showErrors(const QString &text, const QStringList &errors)
{
    constexpr int Shown = 5;
    auto *box = new QMessageBox(QMessageBox::Warning, QStringLiteral("File operation failed"), text);
    QString info = errors.mid(0, Shown).join(QLatin1Char('\n'));
    if (errors.size() > Shown) {
        info += QStringLiteral("\n…and %1 more").arg(errors.size() - Shown);
        box->setDetailedText(errors.join(QLatin1Char('\n')));
    }
    box->setInformativeText(info);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

}
