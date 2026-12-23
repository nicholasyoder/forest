# Testing, Fuzzing & Diagnostics Plan (0.14.0 / 0.16.0)

Testing foundation, invariant checks, fuzz targets, and `forest-report`
diagnostic bundler for Forest, sized for a single-maintainer C++/Qt6 codebase
running headlessly on CPU (with Biome on
`WLR_BACKENDS=headless WLR_RENDERER=pixman`, no GPU CI needed). Sections 1–4
landed for 0.14.0; Section 5 remains scheduled for 0.16.0 in
[`docs/roadmap.md`](roadmap.md).

## 1. Pure-logic unit tests (`forest/tests/`, 0.14.0)

Add `enable_testing()` and `option(FOREST_BUILD_TESTS ... ON)` to the
top-level `CMakeLists.txt`, plus `%check` (`%ctest`) to
`packaging/forest.spec`. Target pure-logic modules with zero Wayland or UI
dependencies first:

- **`forest-theme` (`library/forest-theme/include/forest-theme/foresttheme.h`):**
  `chain()` ordering, missing/cyclic parents, `[Palette]` override precedence,
  `colorScheme()`, `applyAccent()`, and WCAG `highlightedTextFor()` contrast.
- **Notification sanitization & image decoding (`services-app/notifications/notifypopup.cpp`):**
  extract `sanitize_markup()` and `decode_image_data()` into a testable helper;
  test allowlisted tags, rejected URL schemes (`javascript:`, `file:`), entity
  double-unescaping, and malformed `(iiibiiay)` dimensions/rowstrides.
- **Display layout & Night Light math (`library/outputs/`):**
  `layoutedit` overlap/snap normalization, `nightlightmath`
  `temperatureToRgb()` / `fillGammaTable()` / `evaluateSchedule()` across
  midnight wrap-around, and `displayprofiles` matching/serialization.
- **Hotkey & D-Bus action codec (`library/hotkeyconfig/`):**
  `parseDBusAction()` / `formatDBusAction()` round-trips (including `=` inside
  `arg`), `sameTarget()`, `takesActivationToken()`.
- **Settings migrations (`forest/settings_upgrade_manager.cpp`):**
  run against fixture `QSettings` files from v0.7.9 through v0.13.0 in
  `QTemporaryDir` to guarantee idempotency and no user-config clobbering.
- **File operations (`library/fileops/filejob.cpp`):**
  atomic staging/swap, never replacing a directory with a file, symlink
  preservation (`isRealDir`/`isInside`), conflict choices, permissions.
- **JSON/config codecs (`library/{mounts,volume,clipboard}/`):**
  malformed JSON, URI parsing, persistence round-trips.

## 2. Replayable fuzz targets (0.14.0)

Use a single `LLVMFuzzerTestOneInput(const uint8_t*, size_t)` entry point per
target asserting functional invariants via `__builtin_trap()`, paired with a
~150-line `fuzz/replay.c` driver that compiles with GCC or Clang and replays a
checked-in seed corpus plus `--random 5000` seeded inputs inside normal
`ctest` (and also builds with `-fsanitize=fuzzer,address,undefined` on demand):

- `fuzz_notifications`: `sanitize_markup()` + `decode_image_data()` (untrusted
  bytes from arbitrary session-bus clients).
- `fuzz_theme`: `foresttheme.h` parsing on malformed `theme.conf` inputs.
- `fuzz_hotkey_dbus`: `parseDBusAction()` round-trips.
- `fuzz_codecs`: `mounts`, `volume`, and `clipboard` JSON/URI codecs.

## 3. Lightweight invariant checks & build hardening (0.14.0)

Small stdlib-Python scripts wired into `ctest`:

- **QSS selector & theme contract check:** verify every `#biome*` selector and
  dynamic property in `usr/share/forest/themes/*/biome.css` (and Biome's
  `builtin.qss`) matches real `setObjectName`/`setProperty` calls in Biome's
  `decoration/*.cpp`; verify every visible theme resolves `parent_themes` with
  valid `[Palette]` keys and icon `url(...)` paths.
- **D-Bus & applet metadata contract check:** verify every
  `forestbus::Endpoint` matches a `Q_CLASSINFO("D-Bus Interface", ...)`
  registration, and every applet whose `.json` has `settings` has a
  page module naming it.
- **Docs/version consistency check:** check version agreement across
  `CMakeLists.txt`, `etc/forest/Forest.conf.in`, `packaging/forest.spec`,
  `README.md`, and `debian/control` `biome >=` version, plus resolve relative
  Markdown links in `docs/`.
- **CMake hardening:** add `check_linker_flag(CXX "LINKER:-z,relro,-z,now" ...)`
  and `CMAKE_EXPORT_COMPILE_COMMANDS=ON` so local `Desktop-Debug` builds match
  Fedora RPM link behavior and catch unresolved plugin symbols immediately.
  Add an ASan+UBSan CMake preset for running `ctest`.

## 4. `forest-report` & logging polish (0.14.0)

- **Logging quick wins:** write a 3-line header to `biome.log` in
  `startforest-wayland` (UTC timestamp, `/proc/sys/kernel/random/boot_id`,
  `rpm -q biome forest`), and bump `FLogger` rotation from 1 MiB to 4–8 MiB.
- **`forest-report` (~350-line stdlib-Python CLI, no Qt/Wayland dependency):**
  usable from a TTY/SSH after a crash and triggerable from Settings → System →
  Hardware/About. Collects into a local `forest-report-<timestamp>.zip` with
  strict subprocess timeouts and file-size caps:
  - `report.md` concise summary.
  - `system/`: `rpm -q` versions (forest, biome, wlroots, qt6, mesa, portals,
    pipewire, wireplumber), `/etc/os-release`, `uname -a`, `lspci` graphics,
    `wpctl status`, portal configs, and `coredumpctl list` metadata
    (backtraces opt-in via `--include-backtraces`).
  - `logs/`: `~/.local/share/forest/logs/*.log*`, bounded `journalctl --user`
    for `forest-session.target`/portals/pipewire, kernel GPU warnings.
  - `config/`: allowlisted `Forest.conf`, `Panel.conf`, `panel/*.conf`, `Displays.conf`,
    `Mounts.conf`, `Biome.conf`, `/etc/biome/conf.d/*` (never full `$HOME` or
    full `env`).
  - **Privacy redactor:** consistently replaces `$HOME`, `$USER`, hostname,
    secrets/tokens/URL credentials, UUIDs/serials, and maps MAC addresses to
    consistent `<mac-N>` tokens (also offer redaction in `HardwareInfo`'s
    "Copy Report").

## 5. Service harnesses & release tooling (0.16.0)

- **`PrivateBus` Python harness:** spawns `dbus-daemon --nofork` with an empty
  `<busconfig>` (no `<servicedir>`, never activating host services) and
  tears down entire process groups (`os.killpg` + `PR_SET_PDEATHSIG`).
- **Private PipeWire + WirePlumber fixture:** runs private `pipewire`,
  `pipewire-pulse`, and `wireplumber` with null sinks (CTest exit code `77`
  skip if unavailable) to test `PulseAudioEngine` sink/source discovery,
  default switching, mute/volume steps, and restart recovery.
- **Tiny fake D-Bus daemons on `PrivateBus`:** fake UPower (battery levels,
  coarse devices, BT `IsPresent=false`), fake `StatusNotifierItem`
  (`ItemIsMenu`, `Activate` error fallback, late registration), and fake
  Polkitd (queue/retry-cap testing without touching PAM).
- **Offscreen `forest-settings` smoke test:** run `forest-settings` with
  `QT_QPA_PLATFORM=offscreen` instantiating every settings plugin page to
  catch broken plugin symbols or crashes automatically.
- **Clean-install & upgrade RPM smoke script:** run `rpm -V`, `ldd` checks on
  all binaries + `/usr/lib64/forest/{,panel/,settings/}*.so` +
  `libforestplatformtheme.so`, and portal/PAM/session file checks in
  `fedora-testing` for both fresh installs and `dnf upgrade` from the previous
  release.
- **`release-prep.py` (~180 lines):** automates `docs/release-checklist.md`
  across both repos (`check` version/spec/new-file drift; `bump` versions +
  shared `convert-changelog-rpm.sh` for both Forest and Biome; `build-and-lint`
  chaining `forest-theme-devel` from Forest's `mock` build into Biome's `mock`
  build + `rpmlint`), keeping GPG signing and GitHub releases local.
