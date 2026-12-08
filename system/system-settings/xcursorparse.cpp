// SPDX-License-Identifier: LGPL-3.0-or-later

#include "xcursorparse.h"

#include <QDir>
#include <QFile>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace xcursor {

namespace {

constexpr uint32_t kXcursorMagic = 0x72756358u; // "Xcur" LE
constexpr uint32_t kImageChunkType = 0xfffd0002u;
constexpr uint32_t kFileHeaderLen = 16u;
constexpr uint32_t kTocEntryLen = 12u;
constexpr uint32_t kMaxHeaderLen = 65536u;
constexpr uint32_t kMaxTocEntries = 65536u;
constexpr uint32_t kMaxNominalSize = 512u;
constexpr int kMaxFallbackFiles = 16;

uint32_t readU32LE(const uchar *p)
{
    return uint32_t(p[0])
         | (uint32_t(p[1]) << 8)
         | (uint32_t(p[2]) << 16)
         | (uint32_t(p[3]) << 24);
}

bool readExact(int fd, uchar *dst, size_t len)
{
    size_t got = 0;
    while (got < len) {
        const ssize_t n = read(fd, dst + got, len - got);
        if (n > 0) {
            got += size_t(n);
        } else if (n == 0) {
            return false;
        } else if (errno != EINTR) {
            return false;
        }
    }
    return true;
}

bool isValidThemeName(const QString &name)
{
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        return false;
    for (const QChar ch : name) {
        if (ch == u'/' || ch == u'\\' || ch == u'\0')
            return false;
    }
    return true;
}

} // namespace

QList<int> parseNominalSizes(QByteArrayView data)
{
    if (data.size() < qsizetype(kFileHeaderLen))
        return {};

    const auto *bytes = reinterpret_cast<const uchar *>(data.data());
    const uint32_t magic = readU32LE(bytes);
    const uint32_t headerLen = readU32LE(bytes + 4);
    const uint32_t ntoc = readU32LE(bytes + 12);

    if (magic != kXcursorMagic || headerLen < kFileHeaderLen || headerLen > kMaxHeaderLen
        || ntoc == 0 || ntoc > kMaxTocEntries) {
        return {};
    }

    const uint64_t tocEnd = uint64_t(headerLen) + uint64_t(ntoc) * kTocEntryLen;
    if (tocEnd > uint64_t(data.size()))
        return {};

    QList<int> sizes;
    for (uint32_t i = 0; i < ntoc; ++i) {
        const uint64_t off = uint64_t(headerLen) + uint64_t(i) * kTocEntryLen;
        const uint32_t type = readU32LE(bytes + off);
        const uint32_t subtype = readU32LE(bytes + off + 4);
        const uint32_t position = readU32LE(bytes + off + 8);
        if (type == kImageChunkType && subtype >= 1u && subtype <= kMaxNominalSize
            && uint64_t(position) >= tocEnd) {
            sizes.append(static_cast<int>(subtype));
        }
    }

    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    return sizes;
}

QList<int> readFileNominalSizes(const QString &filePath)
{
    if (filePath.isEmpty())
        return {};

    const QByteArray encoded = QFile::encodeName(filePath);
    // Cursor names are commonly symlinks (left_ptr -> default), so follow symlinks
    // but guard against blocking FIFOs/device nodes with O_NONBLOCK + S_ISREG.
    const int fd = open(encoded.constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return {};

    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < off_t(kFileHeaderLen)) {
        close(fd);
        return {};
    }

    uchar header[kFileHeaderLen];
    if (!readExact(fd, header, kFileHeaderLen)) {
        close(fd);
        return {};
    }

    const uint32_t magic = readU32LE(header);
    const uint32_t headerLen = readU32LE(header + 4);
    const uint32_t ntoc = readU32LE(header + 12);
    if (magic != kXcursorMagic || headerLen < kFileHeaderLen || headerLen > kMaxHeaderLen
        || ntoc == 0 || ntoc > kMaxTocEntries) {
        close(fd);
        return {};
    }

    const uint64_t tocEnd = uint64_t(headerLen) + uint64_t(ntoc) * kTocEntryLen;
    if (tocEnd > uint64_t(st.st_size)) {
        close(fd);
        return {};
    }

    QByteArray buf(static_cast<qsizetype>(tocEnd), Qt::Uninitialized);
    std::copy_n(header, kFileHeaderLen, reinterpret_cast<uchar *>(buf.data()));
    const size_t rest = size_t(tocEnd - kFileHeaderLen);
    const bool ok = (rest == 0)
        || readExact(fd, reinterpret_cast<uchar *>(buf.data()) + kFileHeaderLen, rest);
    close(fd);
    if (!ok)
        return {};
    return parseNominalSizes(buf);
}

QList<int> themeNominalSizes(const QString &themeName, const QStringList &searchDirs)
{
    if (!isValidThemeName(themeName))
        return {};

    static const QStringList kPrimaryCursors = {
        QStringLiteral("left_ptr"),
        QStringLiteral("default"),
        QStringLiteral("arrow"),
        QStringLiteral("top_left_arrow"),
    };

    for (const QString &root : searchDirs) {
        const QDir cursorsDir(QDir(root).filePath(themeName + QStringLiteral("/cursors")));
        if (!cursorsDir.exists())
            continue;

        for (const QString &name : kPrimaryCursors) {
            const QList<int> sizes = readFileNominalSizes(cursorsDir.filePath(name));
            if (!sizes.isEmpty())
                return sizes;
        }

        const QStringList entries = cursorsDir.entryList(QDir::Files | QDir::Readable, QDir::Name);
        const qsizetype limit = std::min<qsizetype>(entries.size(), kMaxFallbackFiles);
        for (qsizetype i = 0; i < limit; ++i) {
            const QList<int> sizes = readFileNominalSizes(cursorsDir.filePath(entries.at(i)));
            if (!sizes.isEmpty())
                return sizes;
        }
    }
    return {};
}

int snapSize(int requested, const QList<int> &availableSizes)
{
    if (availableSizes.isEmpty())
        return std::clamp(requested, kMinFallbackSize, kMaxFallbackSize);

    int best = availableSizes.first();
    int bestDist = std::abs(best - requested);
    for (qsizetype i = 1; i < availableSizes.size(); ++i) {
        const int cand = availableSizes.at(i);
        const int dist = std::abs(cand - requested);
        if (dist < bestDist) {
            best = cand;
            bestDist = dist;
        }
    }
    return best;
}

int stepSize(int current, int steps, const QList<int> &availableSizes)
{
    if (availableSizes.isEmpty())
        return std::clamp(current + steps, kMinFallbackSize, kMaxFallbackSize);
    if (steps == 0)
        return snapSize(current, availableSizes);

    if (steps > 0) {
        auto it = std::upper_bound(availableSizes.cbegin(), availableSizes.cend(), current);
        if (it == availableSizes.cend())
            return availableSizes.last();
        const qsizetype idx = std::distance(availableSizes.cbegin(), it);
        const qsizetype target = std::min<qsizetype>(idx + steps - 1, availableSizes.size() - 1);
        return availableSizes.at(target);
    }

    auto it = std::lower_bound(availableSizes.cbegin(), availableSizes.cend(), current);
    if (it == availableSizes.cbegin())
        return availableSizes.first();
    const qsizetype idx = std::distance(availableSizes.cbegin(), it);
    const qsizetype target = std::max<qsizetype>(0, idx + steps);
    return availableSizes.at(target);
}

} // namespace xcursor
