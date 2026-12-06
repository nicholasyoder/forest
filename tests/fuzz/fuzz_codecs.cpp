// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fuzz.h"
#include "library/clipboard/clipboarditem.h"
#include "library/mounts/mountitem.h"
#include "library/mounts/mountsconfig.h"
#include "library/volume/volumeconfig.h"
#include "library/volume/volumestate.h"

#include <QString>
#include <QUrl>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const QString raw = QString::fromUtf8(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));

    // MountItem & MountsConfig JSON codecs.
    const auto mountItems = mounts::fromJson(raw);
    for (const auto &it : mountItems)
        FOREST_FUZZ_CHECK(!it.id.isEmpty());
    if (!mountItems.isEmpty()) {
        const auto rt = mounts::fromJson(mounts::toJson(mountItems));
        FOREST_FUZZ_CHECK(rt.size() == mountItems.size());
    }

    const auto mcfg = mounts::MountsConfig::fromJson(raw);
    for (const auto &s : mcfg.sshfsMounts)
        FOREST_FUZZ_CHECK(s.port >= 0 && s.port <= 65535);
    (void)mounts::MountsConfig::fromJson(mcfg.toJson());

    // Mounts URI & SSHFS normalizers.
    QString err;
    const QString normShare = mounts::normalizeShareUri(raw, &err);
    if (!normShare.isEmpty()) {
        const QUrl u(normShare);
        FOREST_FUZZ_CHECK(u.isValid() && u.password().isEmpty());
        FOREST_FUZZ_CHECK(mounts::isSupportedShareScheme(u.scheme()));
    }
    (void)mounts::sanitizeUri(raw);
    (void)mounts::defaultShareName(raw);
    (void)mounts::urisMatchOrEnclose(raw, normShare);

    const QString normMp = mounts::normalizeMountPoint(raw, &err);
    if (!normMp.isEmpty()) {
        FOREST_FUZZ_CHECK(normMp.startsWith(QLatin1Char('/')));
        FOREST_FUZZ_CHECK(!mounts::isProtectedMountPoint(normMp));
    }

    const QString normHost = mounts::normalizeSshfsHost(raw, &err);
    if (!normHost.isEmpty())
        FOREST_FUZZ_CHECK(!normHost.startsWith(QLatin1Char('-')));

    const QString normUser = mounts::normalizeSshfsUser(raw, &err);
    if (!normUser.isEmpty())
        FOREST_FUZZ_CHECK(!normUser.startsWith(QLatin1Char('-')));

    (void)mounts::normalizeSshfsRemotePath(raw, &err);
    const QString normSshMp = mounts::normalizeSshfsMountPoint(raw, &err);
    if (!normSshMp.isEmpty()) {
        FOREST_FUZZ_CHECK(normSshMp.startsWith(QLatin1Char('/')));
        FOREST_FUZZ_CHECK(!mounts::isProtectedMountPoint(normSshMp));
    }

    QString u, h, p;
    if (mounts::parseSshfsRemote(raw, &u, &h, &p)) {
        FOREST_FUZZ_CHECK(!h.isEmpty());
        (void)mounts::formatSshfsRemote(u, h, p);
    }

    // VolumeState JSON codec.
    const auto vol = volume::fromJson(raw);
    FOREST_FUZZ_CHECK(vol.maxVolume >= 1);
    FOREST_FUZZ_CHECK(vol.step >= volumeconfig::step_min && vol.step <= volumeconfig::step_max);
    (void)volume::fromJson(volume::toJson(vol));

    // ClipboardItem JSON codec.
    const auto clips = clipboard::fromJson(raw);
    if (!clips.isEmpty()) {
        const auto rt = clipboard::fromJson(clipboard::toJson(clips));
        FOREST_FUZZ_CHECK(rt.size() == clips.size());
    }

    return 0;
}
