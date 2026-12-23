#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
"""Unit tests for tools/forest-report redaction, caps, allowlist, and zip bundle layout."""

import importlib.machinery
import importlib.util
import os
import stat
import sys
import tempfile
import zipfile
from pathlib import Path


def load_forest_report(repo: Path):
    sys.dont_write_bytecode = True
    script = repo / "tools" / "forest-report"
    loader = importlib.machinery.SourceFileLoader("forest_report", str(script))
    spec = importlib.util.spec_from_loader("forest_report", loader)
    mod = importlib.util.module_from_spec(spec)
    loader.exec_module(mod)
    return mod


def test_redactor(mod) -> None:
    r = mod.Redactor(home="/home/alice", user="alice", hostname="workstation.lan")
    sample = (
        "Path: /home/alice/Documents/secret.txt owned by alice on workstation.lan (workstation)\n"
        "URL: smb://alice:hunter2@nas.local/share\n"
        "Auth: Authorization: Bearer eyJhbGciOiJIUzI1NiJ9.secret\n"
        "Token: XDG_ACTIVATION_TOKEN=tok-99999 password=mysecret\n"
        "MACs: aa:bb:cc:dd:ee:01 and AA-BB-CC-DD-EE-01 and 11:22:33:44:55:66 and 00:00:00:00:00:00\n"
        "UUID: 12345678-1234-5678-1234-567812345678 again 12345678-1234-5678-1234-567812345678\n"
        "key=Dell|U2720Q|SN998877\n"
        "serial=ABC12345\n"
    )
    out = r.redact(sample)

    for forbidden in (
        "/home/alice",
        "alice",
        "workstation",
        "hunter2",
        "eyJhbGciOiJIUzI1NiJ9",
        "tok-99999",
        "mysecret",
        "aa:bb:cc:dd:ee:01",
        "11:22:33:44:55:66",
        "12345678-1234-5678-1234-567812345678",
        "SN998877",
        "ABC12345",
    ):
        assert forbidden not in out, f"Leaked sensitive string {forbidden!r} in:\n{out}"

    assert "/home/<user>/Documents/secret.txt" in out
    assert "smb://<user>:<redacted>@nas.local/share" in out
    assert "Authorization: Bearer <redacted>" in out
    assert "00:00:00:00:00:00" in out, "all-zero placeholder MAC preserved"
    assert out.count("<mac-1>") == 2, "identical MACs in different case/delimiters map to same token"
    assert "<mac-2>" in out
    assert out.count("<uuid-1>") == 2, "identical UUIDs map to same token"
    assert "key=Dell|U2720Q|<serial-1>" in out


def test_bundle_allowlist_and_caps(mod) -> None:
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        home = root / "home" / "bob"
        cfg = home / ".config"
        dat = home / ".local" / "share"
        etc = root / "etc"
        share = root / "usr" / "share"

        (cfg / "Forest").mkdir(parents=True)
        (cfg / "Biome").mkdir(parents=True)
        (cfg / "Forest" / "Forest.conf").write_text("[General]\ntheme=Round-Dark\n", encoding="utf-8")
        (cfg / "Forest" / "Mounts.conf").write_text(
            "uri=smb://bob:topsecret@fileserver/share\nuuid=aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee\n",
            encoding="utf-8",
        )
        (cfg / "Forest" / "panel").mkdir()
        (cfg / "Forest" / "panel" / "clock-1.conf").write_text("[General]\n12hour=false\n", encoding="utf-8")
        # Non-allowlisted secret file in $HOME and ~/.config/Forest must NOT be collected.
        (home / ".ssh").mkdir(parents=True)
        (home / ".ssh" / "id_ed25519").write_text("PRIVATE-KEY-DATA", encoding="utf-8")
        (cfg / "Forest" / "ClipboardHistory.json").write_text("PRIVATE-CLIPBOARD", encoding="utf-8")

        (dat / "forest" / "logs").mkdir(parents=True)
        # Oversized log should be tail-capped.
        big_log = ("old-noise\n" * 300000) + f"[2026-12-06] [CRITICAL] boom at {home}/x\n"
        (dat / "forest" / "logs" / "forest.log").write_text(big_log, encoding="utf-8")

        etc.mkdir(parents=True)
        (etc / "os-release").write_text('PRETTY_NAME="Fedora Linux 45"\n', encoding="utf-8")
        (etc / "biome" / "conf.d").mkdir(parents=True)
        (etc / "biome" / "conf.d" / "50-forest.conf").write_text("[Theme]\nname=Round-Dark\n", encoding="utf-8")

        out_zip = root / "bundle.zip"
        saved, summary = mod.build_bundle(
            out_zip,
            include_backtraces=False,
            redact=True,
            home_dir=home,
            config_home=cfg,
            data_home=dat,
            etc_dir=etc,
            share_dir=share,
            user="bob",
            hostname="bob-pc",
            run_system_commands=False,
        )
        assert saved == out_zip and out_zip.is_file()
        assert (stat.S_IMODE(out_zip.stat().st_mode) & 0o077) == 0, "bundle zip is 0600 private"

        with zipfile.ZipFile(out_zip) as zf:
            names = set(zf.namelist())
            assert "report.md" in names
            assert "config/Forest.conf" in names
            assert "config/Mounts.conf" in names
            assert "config/panel/clock-1.conf" in names
            assert "config/biome-conf.d/50-forest.conf" in names
            assert "logs/forest.log" in names
            assert "system/os-release.txt" in names
            assert not any("id_ed25519" in n or "ClipboardHistory" in n for n in names), "non-allowlisted files excluded"

            mounts_txt = zf.read("config/Mounts.conf").decode("utf-8")
            assert "topsecret" not in mounts_txt and "bob" not in mounts_txt
            assert "<uuid-1>" in mounts_txt

            log_txt = zf.read("logs/forest.log").decode("utf-8")
            assert "truncated earlier" in log_txt, "oversized log tail-truncated"
            assert "[CRITICAL] boom at /home/<user>/x" in log_txt, "tail preserved and redacted"
            assert str(home) not in log_txt
            assert "bob" not in log_txt

        assert "Fedora Linux 45" in summary
        assert "/home/bob" not in summary


def main() -> int:
    repo = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
    mod = load_forest_report(repo)
    test_redactor(mod)
    test_bundle_allowlist_and_caps(mod)
    print("forest_report: all passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
