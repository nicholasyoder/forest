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
LENGTH_TOKEN_RE = re.compile(r"^[+-]?(?:\d+(?:\.\d+)?|\.\d+)(?:px|pt)?$", re.IGNORECASE)
SCALING_FUNCS = {"fixed", "scaled", "max"}
KNOWN_CSS_FUNCS = SCALING_FUNCS | {
    "rgb", "rgba", "hsv", "hsva", "hsl", "hsla",
    "qlineargradient", "qradialgradient", "qconicalgradient",
    "palette", "url",
}


def strip_css_comments(text: str) -> str:
    return re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)


def _skip_string(text: str, i: int) -> int:
    quote = text[i]
    i += 1
    while i < len(text):
        if text[i] == "\\" and i + 1 < len(text):
            i += 2
            continue
        if text[i] == quote:
            return i + 1
        i += 1
    return len(text)


def _find_matching_paren(text: str, open_idx: int) -> int:
    depth = 1
    i = open_idx + 1
    while i < len(text):
        c = text[i]
        if c in ("'", '"'):
            i = _skip_string(text, i)
        elif c == "(":
            depth += 1
            i += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return i
            i += 1
        else:
            i += 1
    return -1


def _split_top_level_comma(text: str) -> list[str]:
    parts: list[str] = []
    depth = 0
    start = 0
    i = 0
    while i < len(text):
        c = text[i]
        if c in ("'", '"'):
            i = _skip_string(text, i)
        elif c == "(":
            depth += 1
            i += 1
        elif c == ")":
            depth = max(0, depth - 1)
            i += 1
        elif c == "," and depth == 0:
            parts.append(text[start:i])
            start = i + 1
            i += 1
        else:
            i += 1
    parts.append(text[start:])
    return parts


def _validate_scaling_expr(expr: str, single_value: bool) -> str | None:
    s = expr.strip()
    if not s:
        return "empty argument"
    items = 0
    i = 0
    while i < len(s):
        if s[i].isspace():
            i += 1
            continue
        m = re.match(r"([A-Za-z_][A-Za-z0-9_-]*)\(", s[i:])
        if m:
            fn = m.group(1).lower()
            open_idx = i + len(m.group(1))
            close_idx = _find_matching_paren(s, open_idx)
            if close_idx < 0:
                return f"unclosed {m.group(1)}("
            inner = s[open_idx + 1:close_idx]
            if fn in ("fixed", "scaled"):
                err = _validate_scaling_expr(inner, single_value=single_value)
                if err:
                    return f"in {fn}(): {err}"
            elif fn == "max":
                args = _split_top_level_comma(inner)
                if len(args) < 2:
                    return "max() requires at least 2 arguments"
                for arg in args:
                    err = _validate_scaling_expr(arg, single_value=True)
                    if err:
                        return f"in max(): {err}"
            else:
                return f"unexpected function {m.group(1)}() inside scaling expression"
            items += 1
            i = close_idx + 1
        else:
            j = i
            while j < len(s) and not s[j].isspace() and s[j] not in "(),":
                j += 1
            tok = s[i:j]
            if not tok or not LENGTH_TOKEN_RE.match(tok):
                return f"invalid length token {tok!r}"
            items += 1
            i = j
    if single_value and items != 1:
        return f"expected a single length, got {items} items in {s!r}"
    return None


def check_css_functions(raw: str, rel_path: Path, errors: list[str]) -> None:
    i = 0
    while i < len(raw):
        c = raw[i]
        if c in ("'", '"'):
            i = _skip_string(raw, i)
            continue
        if c != "{":
            i += 1
            continue
        # Scan inside declaration block until matching '}'.
        i += 1
        block_start = i
        while i < len(raw) and raw[i] != "}":
            if raw[i] in ("'", '"'):
                i = _skip_string(raw, i)
            else:
                i += 1
        block = raw[block_start:i]
        i += 1

        # Split declarations on unquoted ';', then inspect value after first ':'.
        decls: list[str] = []
        d_start = 0
        j = 0
        while j < len(block):
            if block[j] in ("'", '"'):
                j = _skip_string(block, j)
            elif block[j] == ";":
                decls.append(block[d_start:j])
                d_start = j + 1
                j += 1
            else:
                j += 1
        decls.append(block[d_start:])

        for decl in decls:
            if ":" not in decl:
                continue
            _, val = decl.split(":", 1)
            k = 0
            while k < len(val):
                ch = val[k]
                if ch in ("'", '"'):
                    k = _skip_string(val, k)
                    continue
                if ch == "#":
                    k += 1
                    while k < len(val) and (val[k].isalnum() or val[k] in "_-"):
                        k += 1
                    continue
                if ch.isalpha() or ch == "_" or (ch == "-" and k + 1 < len(val) and (val[k + 1].isalpha() or val[k + 1] in "_-")):
                    start = k
                    k += 1
                    while k < len(val) and (val[k].isalnum() or val[k] in "_-"):
                        k += 1
                    ident = val[start:k]
                    if k < len(val) and val[k] == "(":
                        fn = ident.lower()
                        close_idx = _find_matching_paren(val, k)
                        if close_idx < 0:
                            errors.append(f"{rel_path}: unclosed function call {ident}(")
                            k += 1
                            continue
                        if fn not in KNOWN_CSS_FUNCS:
                            errors.append(f"{rel_path}: unknown CSS function {ident}()")
                        elif fn in SCALING_FUNCS:
                            inner = val[k + 1:close_idx]
                            if fn == "max":
                                args = _split_top_level_comma(inner)
                                if len(args) < 2:
                                    errors.append(f"{rel_path}: max() requires at least 2 arguments")
                                else:
                                    for arg in args:
                                        err = _validate_scaling_expr(arg, single_value=True)
                                        if err:
                                            errors.append(f"{rel_path}: invalid max() argument: {err}")
                            else:
                                err = _validate_scaling_expr(inner, single_value=False)
                                if err:
                                    errors.append(f"{rel_path}: invalid {fn}() expression: {err}")
                        # Skip inside url() and already-validated scaling calls; descend into gradients for rgb/rgba.
                        if fn == "url" or fn in SCALING_FUNCS:
                            k = close_idx + 1
                        else:
                            k += 1
                        continue
                k += 1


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

        # Verify all CSS files in this layer have balanced braces, valid functions, and valid /usr/share/forest URLs.
        for css_file in sorted(entry.glob("*.css")):
            rel = css_file.relative_to(repo)
            raw = strip_css_comments(css_file.read_text(encoding="utf-8"))
            if raw.count("{") != raw.count("}"):
                errors.append(f"{rel}: unbalanced CSS braces")
            check_css_functions(raw, rel, errors)
            for url in URL_RE.findall(raw):
                if url.startswith("/usr/share/forest/"):
                    target = repo / url.lstrip("/")
                    if not target.is_file():
                        errors.append(f"{rel}: missing icon/asset {url}")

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
