// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "library/clipboard/clipboarditem.h"
#include "library/mounts/mountitem.h"
#include "library/mounts/mountsconfig.h"
#include "library/volume/volumeconfig.h"
#include "library/volume/volumestate.h"

#include <QCoreApplication>
#include <QTemporaryDir>

int main(int argc, char **argv) {
    QTemporaryDir homeDir;
    QTemporaryDir cfgDir;
    EXPECT(homeDir.isValid() && cfgDir.isValid(), "temp dirs valid");
    qputenv("HOME", homeDir.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", cfgDir.path().toUtf8());

    QCoreApplication app(argc, argv);

    // --- mounts: MountItem JSON codec ---
    {
        mounts::MountItem a;
        a.id = "drive-1";
        a.kind = "drive";
        a.name = "Backup";
        a.uuid = "1234-ABCD";
        a.mountPath = "/mnt/backup";
        a.totalBytes = 1000000;
        a.freeBytes = 400000;
        a.mounted = true;
        a.canUnmount = true;
        a.removable = true;

        const QString json = mounts::toJson({a});
        const QList<mounts::MountItem> parsed = mounts::fromJson(json);
        EXPECT(parsed.size() == 1 && parsed[0].id == "drive-1" && parsed[0].totalBytes == 1000000 && parsed[0].mounted,
            "MountItem JSON round-trip");

        EXPECT(mounts::fromJson("").isEmpty(), "MountItem empty JSON -> empty");
        EXPECT(mounts::fromJson("{not-an-array}").isEmpty(), "MountItem object JSON -> empty");
        EXPECT(mounts::fromJson("[123, {}, {\"id\":\"\"}, {\"id\":\"ok\"}]").size() == 1,
            "MountItem skips non-objects and empty ids");
    }

    // --- mounts: URI normalization, SSHFS helpers, MountsConfig JSON & QSettings ---
    {
        QString err;
        EXPECT(mounts::normalizeShareUri("SMB://user:secret@NAS.local:445/media/", &err)
                == "smb://user@nas.local/media/",
            "normalizeShareUri lowercases host/scheme and strips password and default port");
        EXPECT(mounts::normalizeShareUri("smb://nas.local/", &err).isEmpty() && !err.isEmpty(),
            "SMB without share name rejected");
        EXPECT(mounts::normalizeShareUri("http://example.com/share", &err).isEmpty(),
            "unsupported scheme rejected");
        EXPECT(mounts::sanitizeUri("sftp://alice:pw123@host/dir") == "sftp://alice@host/dir",
            "sanitizeUri strips password");
        EXPECT(mounts::urisMatchOrEnclose("ssh://HOST:22/home/a/sub", "sftp://host/home/a/"),
            "urisMatchOrEnclose normalizes ssh/sftp, case, default port, enclosing path");
        EXPECT(!mounts::urisMatchOrEnclose("sftp://host/home/ab", "sftp://host/home/a"),
            "urisMatchOrEnclose checks path boundary");
        EXPECT(mounts::defaultShareName("smb://nas/photos/") == "photos on nas", "defaultShareName leaf");

        EXPECT(mounts::isProtectedMountPoint("/etc") && mounts::isProtectedMountPoint("/"), "protected paths detected");
        EXPECT(mounts::normalizeMountPoint("relative/path", &err).isEmpty(), "relative mount point rejected");
        EXPECT(mounts::normalizeMountPoint("/mnt/my drive", &err).isEmpty(), "spaces in mount point rejected");
        EXPECT(mounts::normalizeMountPoint("/etc", &err).isEmpty(), "protected mount point rejected");
        EXPECT(mounts::normalizeMountPoint("/mnt/data/../media", &err) == "/mnt/media", "mount point cleaned");

        EXPECT(mounts::normalizeSshfsHost("-evil", &err).isEmpty(), "sshfs host starting with '-' rejected");
        EXPECT(mounts::normalizeSshfsHost("[2001:db8::1]", &err) == "2001:db8::1", "sshfs IPv6 brackets stripped");
        EXPECT(mounts::normalizeSshfsUser("-bad", &err).isEmpty(), "sshfs user starting with '-' rejected");
        EXPECT(mounts::normalizeSshfsMountPoint("~", &err).isEmpty(), "sshfs mounting onto $HOME rejected");
        EXPECT(mounts::normalizeSshfsMountPoint("~/mnt/box", &err) == homeDir.filePath("mnt/box"),
            "sshfs expands ~/ mount point");

        const QString formattedV6 = mounts::formatSshfsRemote("alice", "2001:db8::1", "/srv/data");
        EXPECT(formattedV6 == "alice@[2001:db8::1]:/srv/data", "formatSshfsRemote brackets IPv6");
        QString u, h, p;
        EXPECT(mounts::parseSshfsRemote(formattedV6, &u, &h, &p)
                && u == "alice" && h == "2001:db8::1" && p == "/srv/data",
            "parseSshfsRemote parses bracketed IPv6");
        EXPECT(mounts::parseSshfsRemote("server:/data", &u, &h, &p)
                && u.isEmpty() && h == "server" && p == "/data",
            "parseSshfsRemote parses host:path without user");
        EXPECT(!mounts::parseSshfsRemote("no-colon", &u, &h, &p), "parseSshfsRemote rejects missing colon");

        mounts::MountsConfig cfg;
        cfg.remountDrives.append({"uuid-1", "Data", "drive-harddisk"});
        cfg.shares.append({"share-1", "NAS Media", "smb://alice:secret@nas/media", true});
        cfg.sshfsMounts.append({"ssh-1", "Box", "box.local", 2222, "alice", "/srv", homeDir.filePath("mnt/box"), true});

        const mounts::MountsConfig fromJson = mounts::MountsConfig::fromJson(cfg.toJson());
        EXPECT(fromJson.remountDrives.size() == 1 && fromJson.shares.size() == 1 && fromJson.sshfsMounts.size() == 1,
            "MountsConfig JSON round-trip");
        EXPECT(mounts::MountsConfig::fromJson("not json").shares.isEmpty(), "MountsConfig malformed JSON safe");

        EXPECT(cfg.save(), "MountsConfig save succeeds");
        mounts::MountsConfig reloaded;
        reloaded.load();
        EXPECT(reloaded.shares.size() == 1 && !reloaded.shares[0].uri.contains("secret"),
            "MountsConfig save/load strips share password");
        EXPECT(reloaded.sshfsMounts.size() == 1 && reloaded.sshfsMounts[0].port == 2222,
            "MountsConfig save/load preserves sshfs entry");
    }

    // --- volume: VolumeState JSON codec & icons ---
    {
        volume::VolumeState st;
        st.connected = true;
        st.defaultSink = "sink-b";
        st.maxVolume = 150;
        st.step = 5;
        st.sinks.append({"sink-a", "HDMI", "", "audio-card", 40, false, false});
        st.sinks.append({"sink-b", "Headphones", "Analog", "audio-headphones", 75, false, true});

        const volume::VolumeState back = volume::fromJson(volume::toJson(st));
        EXPECT(back.connected && back.maxVolume == 150 && back.step == 5 && back.sinks.size() == 2,
            "VolumeState JSON round-trip");
        EXPECT(back.activeSink() && back.activeSink()->name == "sink-b", "activeSink finds default");

        const volume::VolumeState clamped = volume::fromJson("{\"maxVolume\":-5,\"step\":999,\"sinks\":\"bad\"}");
        EXPECT(clamped.maxVolume == 1 && clamped.step == volumeconfig::step_max && clamped.sinks.isEmpty(),
            "VolumeState clamps out-of-range fields and ignores bad arrays");
        EXPECT(!volume::fromJson("{{{bad").connected, "VolumeState malformed JSON returns defaults");

        EXPECT(volume::iconForLevel(0, false) == "audio-volume-muted", "0% -> muted icon");
        EXPECT(volume::iconForLevel(50, true) == "audio-volume-muted", "muted -> muted icon");
        EXPECT(volume::iconForLevel(20, false) == "audio-volume-low", "20% -> low icon");
        EXPECT(volume::iconForLevel(50, false) == "audio-volume-medium", "50% -> medium icon");
        EXPECT(volume::iconForLevel(90, false) == "audio-volume-high", "90% -> high icon");
        EXPECT(!volume::inputIconCandidates(50, false).isEmpty(), "inputIconCandidates non-empty");
    }

    // --- clipboard: ClipboardItem JSON codec ---
    {
        clipboard::ClipboardItem it;
        it.id = "clip-1";
        it.kind = "text";
        it.preview = "hello world";
        it.tooltip = "full text";
        it.thumbnailPath = "/tmp/thumb.png";
        it.byteSize = 11;
        it.timestamp = 1700000000;
        it.charCount = 11;
        it.lineCount = 1;
        it.pinned = true;
        it.active = true;

        const QJsonObject persisted = clipboard::toJsonObject(it, false);
        EXPECT(!persisted.contains("thumbnailPath") && !persisted.contains("active"),
            "toJsonObject(includeRuntime=false) omits runtime fields");

        const QList<clipboard::ClipboardItem> back = clipboard::fromJson(clipboard::toJson({it}));
        EXPECT(back.size() == 1 && back[0].id == "clip-1" && back[0].pinned && back[0].active
                && back[0].thumbnailPath == "/tmp/thumb.png",
            "ClipboardItem JSON round-trip preserves runtime fields");
        EXPECT(clipboard::fromJson("not-json").isEmpty(), "ClipboardItem malformed JSON -> empty");
        EXPECT(clipboard::fromJson("[null, 42, \"str\"]").isEmpty(), "ClipboardItem skips non-object entries");
    }

    return foresttest::finish("codecs");
}
