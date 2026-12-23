#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
"""Verify forestbus::Endpoint <-> Q_CLASSINFO and panel applet metadata <-> settings pages."""

import json
import re
import sys
from pathlib import Path

ENDPOINT_RE = re.compile(
    r'inline\s+constexpr\s+Endpoint\s+(\w+)\s*\{\s*[^,]+,\s*"([^"]+)"\s*,\s*"([^"]+)"\s*\}'
)
CLASSINFO_RE = re.compile(r'Q_CLASSINFO\(\s*"D-Bus Interface"\s*,\s*"([^"]+)"\s*\)')
PLUGIN_META_RE = re.compile(r"Q_PLUGIN_METADATA\(\s*IID\s+([^\s,)]+)")
SETTINGS_META_RE = re.compile(r'Q_PLUGIN_METADATA\(\s*IID\s+FOREST_SETTINGS_PLUGIN_IID(?:\s+FILE\s+"([^"]+)")?\s*\)')
ALLOWED_PLUGIN_IIDS = {
    "FOREST_APP_PLUGIN_IID",
    "FOREST_SETTINGS_PLUGIN_IID",
    "FOREST_PANEL_PAGE_IID",
    "FOREST_PANEL_APPLET_FACTORY_IID",
    "QPlatformThemeFactoryInterface_iid",
}
PANEL_PAGE_META_RE = re.compile(r'Q_PLUGIN_METADATA\(\s*IID\s+FOREST_PANEL_PAGE_IID\s+FILE\s+"([^"]+)"\s*\)')
SETTINGS_PAGE_RE = re.compile(
    r"new\s+settings_page\s*\(\s*((?:QLatin1String|QStringLiteral)\s*\([^)]+\)|[^,)]+)"
)
STRING_LITERAL_RE = re.compile(r'(?:QLatin1String|QStringLiteral)?\s*\(?\s*"([^"]+)"\s*\)?')
NAMESPACE_RE = re.compile(r"namespace\s+(\w+)\s*\{(.*?)\n\}", re.DOTALL)
CONST_STR_RE = re.compile(
    r'constexpr\s+(?:const\s+char\s*\*\s*|char\s+)(\w+)(?:\[\])?\s*=\s*"([^"]+)"'
)


SKIP_DIRS = {"build", "rpmbuild", "redhat-linux-build", "tests"}


def should_skip(repo: Path, path: Path) -> bool:
    return any(part in SKIP_DIRS for part in path.relative_to(repo).parts)


def check_dbus_endpoints(repo: Path, errors: list[str]) -> None:
    forestbus_h = repo / "library" / "forestbus" / "forestbus.h"
    endpoints: dict[str, tuple[str, str]] = {}
    for name, path, iface in ENDPOINT_RE.findall(forestbus_h.read_text(encoding="utf-8")):
        endpoints[iface] = (name, path)

    if not endpoints:
        errors.append(f"No forestbus::Endpoint declarations parsed from {forestbus_h}")
        return

    registered: set[str] = set()
    for header in repo.rglob("*.h"):
        if should_skip(repo, header):
            continue
        text = header.read_text(encoding="utf-8", errors="replace")
        registered.update(CLASSINFO_RE.findall(text))

    for iface, (name, path) in sorted(endpoints.items()):
        if iface not in registered:
            errors.append(
                f"forestbus::{name} ({path}, {iface}) has no matching Q_CLASSINFO(\"D-Bus Interface\", \"{iface}\")"
            )

    for iface in sorted(registered):
        if iface.startswith("org.forest") and iface not in endpoints:
            errors.append(
                f"Q_CLASSINFO(\"D-Bus Interface\", \"{iface}\") is not declared in library/forestbus/forestbus.h"
            )


def collect_settings_pages(repo: Path) -> set[str]:
    # Collect constexpr string constants by qualified name (ns::var) and per-file local name.
    qualified_consts: dict[str, str] = {}
    file_consts: dict[Path, dict[str, str]] = {}

    for path in list(repo.rglob("*.h")) + list(repo.rglob("*.cpp")):
        if should_skip(repo, path):
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        local: dict[str, str] = {}
        for var, val in CONST_STR_RE.findall(text):
            local[var] = val
        file_consts[path] = local
        for ns, body in NAMESPACE_RE.findall(text):
            for var, val in CONST_STR_RE.findall(body):
                qualified_consts[f"{ns}::{var}"] = val

    pages: set[str] = set()
    for cpp in repo.rglob("*.cpp"):
        if should_skip(repo, cpp):
            continue
        text = cpp.read_text(encoding="utf-8", errors="replace")
        using_ns = re.findall(r"using\s+namespace\s+(\w+)\s*;", text)
        local_map: dict[str, str] = {}
        for hdr in cpp.parent.glob("*.h"):
            local_map.update(file_consts.get(hdr, {}))
        local_map.update(file_consts.get(cpp, {}))

        for raw_arg in SETTINGS_PAGE_RE.findall(text):
            arg = raw_arg.strip()
            m_lit = STRING_LITERAL_RE.fullmatch(arg)
            if m_lit:
                pages.add(m_lit.group(1))
                continue
            # Unwrap QLatin1String(foo::bar) / QStringLiteral(foo::bar)
            m_wrap = re.fullmatch(r"(?:QLatin1String|QStringLiteral)\s*\(\s*([^)]+)\s*\)", arg)
            expr = m_wrap.group(1).strip() if m_wrap else arg
            if expr in qualified_consts:
                pages.add(qualified_consts[expr])
            elif expr in local_map:
                pages.add(local_map[expr])
            else:
                for ns in using_ns:
                    if f"{ns}::{expr}" in qualified_consts:
                        pages.add(qualified_consts[f"{ns}::{expr}"])
                        break
    return pages


def check_panel_applets(repo: Path, errors: list[str]) -> None:
    """An applet with "settings" needs a page module naming it, with the same title, and vice versa."""
    modules: dict[str, tuple[Path, dict]] = {}
    for header in sorted((repo / "panel").rglob("*.h")):
        m = PANEL_PAGE_META_RE.search(header.read_text(encoding="utf-8", errors="replace"))
        if not m:
            continue
        jf = header.parent / m.group(1)
        try:
            data = json.loads(jf.read_text(encoding="utf-8"))
        except (OSError, ValueError) as exc:
            errors.append(f"{jf.relative_to(repo)}: unreadable settings metadata: {exc!r}")
            continue
        applet = data.get("applet", "")
        if not data.get("name") or not data.get("icon"):
            errors.append(f"{jf.relative_to(repo)}: needs a name and an icon")
        if applet in modules:
            errors.append(f"{jf.relative_to(repo)}: second page module for {applet or 'the panel'!r}")
        modules[applet] = (jf, data)
    if "" not in modules:
        errors.append("No page module for the panel itself")
    modules.pop("", None)

    applet_dirs = sorted(d for d in (repo / "panel" / "panel-plugins").iterdir() if d.is_dir())
    if not applet_dirs:
        errors.append("No panel applets found")
    for directory in applet_dirs:
        applet = directory.name
        jf = directory / f"{applet}.json"
        try:
            data = json.loads(jf.read_text(encoding="utf-8"))
        except (OSError, ValueError) as exc:
            errors.append(f"{jf.relative_to(repo)}: unreadable applet metadata: {exc!r}")
            continue
        if not isinstance(data.get("name"), str) or not data["name"].strip():
            errors.append(f"{jf.relative_to(repo)}: missing or empty 'name'")
        for key in ("settings", "multiple", "stretch"):
            if not isinstance(data.get(key, False), bool):
                errors.append(f"{jf.relative_to(repo)}: {key!r} must be true or false")
        module = modules.pop(applet, None)
        if bool(data.get("settings")) != (module is not None):
            errors.append(f"{jf.relative_to(repo)}: 'settings' doesn't match whether a page module names {applet!r}")
        elif module and module[1].get("name") != data.get("name"):
            errors.append(f"{module[0].relative_to(repo)}: name differs from {jf.name}'s")
    for applet, (jf, _) in modules.items():
        errors.append(f"{jf.relative_to(repo)}: no applet is called {applet!r}")


def check_settings_metadata(repo: Path, errors: list[str]) -> None:
    """Every settings_page needs a named entry in its plugin's JSON, and vice versa."""
    described: set[str] = set()
    for header in repo.rglob("*.h"):
        if should_skip(repo, header):
            continue
        m = SETTINGS_META_RE.search(header.read_text(encoding="utf-8", errors="replace"))
        if not m:
            continue
        if not m.group(1):
            errors.append(f"{header.relative_to(repo)}: settings plugin has no metadata FILE")
            continue
        jf = header.parent / m.group(1)
        try:
            pages = json.loads(jf.read_text(encoding="utf-8"))["pages"]
        except (OSError, ValueError, KeyError) as exc:
            errors.append(f"{jf.relative_to(repo)}: unreadable settings metadata: {exc!r}")
            continue
        for page in pages:
            path = page.get("path", "")
            if not page.get("name") or not page.get("icon"):
                errors.append(f"{jf.relative_to(repo)}: page {path!r} needs a name and an icon")
            if path in described:
                errors.append(f"{jf.relative_to(repo)}: page {path!r} is described twice")
            described.add(path)

    created = collect_settings_pages(repo)
    for path in sorted(created - described):
        errors.append(f"settings_page {path!r} has no entry in its plugin's JSON metadata")
    for path in sorted(described - created):
        errors.append(f"JSON metadata describes {path!r}, but no settings_page has that path")


def check_plugin_iids(repo: Path, errors: list[str]) -> None:
    for path in list(repo.rglob("*.h")) + list(repo.rglob("*.cpp")):
        if should_skip(repo, path):
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for iid in PLUGIN_META_RE.findall(text):
            if iid not in ALLOWED_PLUGIN_IIDS:
                errors.append(
                    f"{path.relative_to(repo)}: Q_PLUGIN_METADATA uses non-interface IID {iid}"
                )


def main() -> int:
    repo = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
    errors: list[str] = []
    check_dbus_endpoints(repo, errors)
    check_panel_applets(repo, errors)
    check_settings_metadata(repo, errors)
    check_plugin_iids(repo, errors)

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    print("check_dbus_applets: all passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
