#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
"""Verify Forest version consistency across build/packaging/docs and relative Markdown links."""

import re
import sys
from pathlib import Path

MD_LINK_RE = re.compile(r"!?\[[^\]]*\]\(([^)\s]+)(?:\s+[\"'][^\"']*[\"'])?\)")


def extract_one(path: Path, pattern: str, label: str, errors: list[str]) -> str | None:
    text = path.read_text(encoding="utf-8")
    m = re.search(pattern, text, re.MULTILINE)
    if not m:
        errors.append(f"Could not find {label} in {path}")
        return None
    return m.group(1)


def check_versions(repo: Path, errors: list[str]) -> None:
    cmake_ver = extract_one(
        repo / "CMakeLists.txt",
        r"project\s*\(\s*forest\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)",
        "project(forest VERSION ...)",
        errors,
    )
    conf_ver = extract_one(
        repo / "etc" / "forest" / "Forest.conf.in",
        r"^version=([0-9]+\.[0-9]+\.[0-9]+)\s*$",
        "version=...",
        errors,
    )
    spec_ver = extract_one(
        repo / "packaging" / "forest.spec",
        r"^Version:\s*([0-9]+\.[0-9]+\.[0-9]+)\s*$",
        "Version: ...",
        errors,
    )
    readme_ver = extract_one(
        repo / "README.md",
        r"forest-([0-9]+\.[0-9]+\.[0-9]+)\.tar\.gz",
        "tarball version in README.md",
        errors,
    )

    def parse_ver(v: str) -> tuple[int, ...]:
        return tuple(int(p) for p in v.split("."))

    changelog_text = (repo / "docs" / "changelog.md").read_text(encoding="utf-8")
    has_unreleased = bool(re.search(r"^\*\s+Unreleased\s*$", changelog_text, re.MULTILINE))

    # Release versions must always match; Forest.conf.in may lead while * Unreleased
    # is open so newly added SettingsUpgradeManager migrations run on dev builds.
    release_versions = {
        "CMakeLists.txt": cmake_ver,
        "packaging/forest.spec": spec_ver,
        "README.md": readme_ver,
    }
    if not has_unreleased:
        release_versions["etc/forest/Forest.conf.in"] = conf_ver

    non_null = {k: v for k, v in release_versions.items() if v is not None}
    if len(set(non_null.values())) > 1:
        summary = ", ".join(f"{k}={v}" for k, v in non_null.items())
        errors.append(f"Version mismatch across files: {summary}")
    elif has_unreleased and conf_ver is not None and cmake_ver is not None:
        if parse_ver(conf_ver) < parse_ver(cmake_ver):
            errors.append(
                f"etc/forest/Forest.conf.in version ({conf_ver}) is older than CMakeLists.txt ({cmake_ver})"
            )

    # Verify biome >= minimum version matches between packaging/forest.spec, README.md, and debian/control.
    spec_text = (repo / "packaging" / "forest.spec").read_text(encoding="utf-8")
    spec_biomes = set(re.findall(r"^Requires:\s*biome\s*>=\s*([0-9]+\.[0-9]+\.[0-9]+)", spec_text, re.MULTILINE))
    if len(spec_biomes) != 1:
        errors.append(f"Expected one consistent biome >= version in packaging/forest.spec, got {sorted(spec_biomes)}")
    deb_text = (repo / "debian" / "control").read_text(encoding="utf-8")
    deb_biomes = set(re.findall(r"biome\s*\(>=\s*([0-9]+\.[0-9]+\.[0-9]+)\)", deb_text))
    if len(deb_biomes) != 1:
        errors.append(f"Expected one consistent biome (>= ...) version in debian/control, got {sorted(deb_biomes)}")
    if spec_biomes and deb_biomes and spec_biomes != deb_biomes:
        errors.append(f"biome minimum version mismatch: forest.spec={sorted(spec_biomes)}, debian/control={sorted(deb_biomes)}")

    readme_text = (repo / "README.md").read_text(encoding="utf-8")
    readme_biomes = set(re.findall(r"`biome >= ([0-9]+\.[0-9]+\.[0-9]+)`", readme_text))
    if spec_biomes and readme_biomes and spec_biomes != readme_biomes:
        errors.append(f"biome minimum version mismatch: forest.spec={sorted(spec_biomes)}, README.md={sorted(readme_biomes)}")


def check_markdown_links(repo: Path, errors: list[str]) -> None:
    md_files = sorted((repo / "docs").glob("*.md")) + [repo / "README.md"]
    for md in md_files:
        if not md.is_file():
            continue
        text = md.read_text(encoding="utf-8")
        # Strip fenced code blocks so code examples aren't parsed as links.
        text = re.sub(r"```.*?```", "", text, flags=re.DOTALL)
        for target in MD_LINK_RE.findall(text):
            if target.startswith(("http://", "https://", "mailto:", "#")):
                continue
            path_part = target.split("#", 1)[0]
            if not path_part:
                continue
            resolved = (md.parent / path_part).resolve()
            if not resolved.exists():
                errors.append(f"{md.relative_to(repo)}: broken relative link {target!r}")


def main() -> int:
    repo = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]
    errors: list[str] = []
    check_versions(repo, errors)
    check_markdown_links(repo, errors)

    if errors:
        for err in errors:
            print(f"FAIL: {err}", file=sys.stderr)
        return 1
    print("check_docs_versions: all passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
