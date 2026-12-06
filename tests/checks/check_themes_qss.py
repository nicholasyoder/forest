#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
"""Verify Forest theme configs, CSS icon URLs, and Biome QSS selector contracts."""

import configparser
import os
import re
import sys
from pathlib import Path

COLOR_RE = re.compile(r"^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$")
URL_RE = re.compile(r"url\(\s*['\"]?([^)'\"]+)['\"]?\s*\)")
BIOME_ID_RE = re.compile(r"#(biome[A-Za-z0-9_]+)")
ATTR_PROP_RE = re.compile(r"\[([A-Za-z_][A-Za-z0-9_-]*)\s*=")


def strip_css_comments(text: str) -> str:
    return re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)


def extract_palette_keys(foresttheme_h: Path) -> set[str]:
    text = foresttheme_h.read_text(encoding="utf-8")
    m = re.search(r"paletteEntries\(\)\s*\{(.*?)\n\}", text, re.DOTALL)
    if not m:
        raise RuntimeError(f"Could not find paletteEntries() in {foresttheme_h}")
    return set(re.findall(r'\{\s*"([^"]+)"\s*,', m.group(1)))


def parse_theme_conf(path: Path) -> configparser.ConfigParser:
    cfg = configparser.ConfigParser(interpolation=None)
    cfg.optionxform = str
    cfg.read(path, encoding="utf-8")
    return cfg


def resolve_chain(themes_dir: Path, name: str, errors: list[str]) -> list[str]:
    visited: set[str] = set()
    active: list[str] = []
    out: list[str] = []

    def visit(layer: str) -> None:
        layer = layer.strip()
        if not layer:
            return
        if layer in active:
            errors.append(f"Cycle in parent_themes for {name}: {' -> '.join(active + [layer])}")
            return
        if layer in visited:
            return
        conf_path = themes_dir / layer / "theme.conf"
        if not conf_path.is_file():
            errors.append(f"Theme {name!r} references missing parent layer {layer!r}")
            return
        visited.add(layer)
        active.append(layer)
        cfg = parse_theme_conf(conf_path)
        raw_parents = cfg.get("General", "parent_themes", fallback="")
        for parent in raw_parents.split(","):
            if parent.strip():
                visit(parent)
        active.pop()
        out.append(layer)

    visit(name)
    return out


def check_themes(repo: Path, errors: list[str]) -> None:
    themes_dir = repo / "usr" / "share" / "forest" / "themes"
    valid_palette_keys = extract_palette_keys(
        repo / "library" / "forest-theme" / "include" / "forest-theme" / "foresttheme.h"
    )

    visible_count = 0
    for entry in sorted(themes_dir.iterdir()):
        if not entry.is_dir():
            continue
        conf_path = entry / "theme.conf"
        if not conf_path.is_file():
            errors.append(f"Theme directory missing theme.conf: {entry.relative_to(repo)}")
            continue

        cfg = parse_theme_conf(conf_path)
        if cfg.has_section("Palette"):
            for key, val in cfg.items("Palette"):
                if key not in valid_palette_keys:
                    errors.append(f"{conf_path.relative_to(repo)}: unknown [Palette] key {key!r}")
                v = val.strip().strip('"').strip("'")
                if not COLOR_RE.match(v):
                    errors.append(f"{conf_path.relative_to(repo)}: invalid [Palette] color {key}={val!r}")

        hidden = cfg.get("General", "hidden", fallback="false").strip().lower() in ("true", "1", "yes")
        if not hidden:
            visible_count += 1
            chain = resolve_chain(themes_dir, entry.name, errors)
            has_biome_css = any((themes_dir / layer / "biome.css").is_file() for layer in chain)
            has_forest_css = any((themes_dir / layer / "forest.css").is_file() for layer in chain)
            if not has_biome_css:
                errors.append(f"Visible theme {entry.name!r} resolves no biome.css in chain {chain}")
            if not has_forest_css:
                errors.append(f"Visible theme {entry.name!r} resolves no forest.css in chain {chain}")

        # Verify all CSS files in this layer have balanced braces and valid /usr/share/forest URLs.
        for css_file in sorted(entry.glob("*.css")):
            raw = strip_css_comments(css_file.read_text(encoding="utf-8"))
            if raw.count("{") != raw.count("}"):
                errors.append(f"{css_file.relative_to(repo)}: unbalanced CSS braces")
            for url in URL_RE.findall(raw):
                if url.startswith("/usr/share/forest/"):
                    target = repo / url.lstrip("/")
                    if not target.is_file():
                        errors.append(f"{css_file.relative_to(repo)}: missing icon/asset {url}")

    if visible_count == 0:
        errors.append("No visible themes found under usr/share/forest/themes")


def check_biome_contract(repo: Path, biome_dir: Path, errors: list[str]) -> None:
    dec_dir = biome_dir / "decoration"
    if not dec_dir.is_dir():
        return

    object_names: set[str] = set()
    properties: set[str] = set()
    for cpp in sorted(dec_dir.glob("*.cpp")):
        text = cpp.read_text(encoding="utf-8")
        object_names.update(re.findall(r'setObjectName\(\s*"([^"]+)"\s*\)', text))
        object_names.update(re.findall(r'DecorationBorder\(\s*"([^"]+)"', text))
        properties.update(re.findall(r'setProperty\(\s*"([^"]+)"', text))

    # Standard QWidget/QAbstractButton properties valid in QSS selectors.
    known_props = properties | {"checked", "enabled", "flat", "hover", "pressed"}

    qss_files = sorted((repo / "usr" / "share" / "forest" / "themes").glob("*/biome.css"))
    builtin_qss = dec_dir / "theme" / "builtin.qss"
    if builtin_qss.is_file():
        qss_files.append(builtin_qss)

    for qss_file in qss_files:
        text = strip_css_comments(qss_file.read_text(encoding="utf-8"))
        # Inspect selector portions (outside declaration blocks `{ ... }`).
        selectors = re.sub(r"\{[^}]*\}", "\n", text)
        for obj_id in sorted(set(BIOME_ID_RE.findall(selectors))):
            if obj_id not in object_names:
                errors.append(f"{qss_file}: selector #{obj_id} has no matching setObjectName in Biome")
        for prop in sorted(set(ATTR_PROP_RE.findall(selectors))):
            if prop not in known_props:
                errors.append(f"{qss_file}: selector property [{prop}=...] has no matching setProperty in Biome")


def main() -> int:
    repo = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
    biome_dir = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else repo.parent / "biome"

    errors: list[str] = []
    check_themes(repo, errors)
    if (biome_dir / "decoration").is_dir():
        check_biome_contract(repo, biome_dir, errors)
    else:
        print(f"check_themes_qss: sibling Biome tree not found at {biome_dir}; skipping cross-repo Biome QSS check")

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    print("check_themes_qss: all passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
