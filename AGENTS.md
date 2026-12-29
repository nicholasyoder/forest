# AGENTS.md

This file provides guidance to AI coding agents when working with code in this repository.

## Build Commands

Build into `build/Desktop-Debug` (not a bare `build/`) — always build there,
and never `rm -rf` it (the user may use Qt Creator on it again). Building there
and running the staging script below is pre-approved: do both whenever a change
should be tested live, then ask the user to restart the session (never restart
it yourself).

```sh
cmake -B build/Desktop-Debug
cmake --build build/Desktop-Debug
```

`build/install_to_staging.sh` (gitignored, not part of the CMake build
itself) installs a `build/Desktop-Debug` build into `/opt/forest-build/usr/`,
which `/usr/bin/forest`, `/usr/lib64/forest`, `/usr/share/forest`, and
`/usr/share/wallpapers/forest` all symlink into — so it needs no `sudo`.
Use it (run from `build/`, after a full build) to stage changes for testing
rather than copying files into `/opt/forest-build` by hand. It always ends with
a `file INSTALL cannot set permissions on "/etc/forest"` error: that step needs
root and runs last, so it's expected and harmless unless something under
`etc/forest/` or `etc/pam.d/` actually changed (then the user has to install
that part manually). Keep new `install()` rules above the `/etc` ones in the
top-level `CMakeLists.txt`, with prefix-relative destinations. Systemd units, D-Bus service files, portal descriptors, the polkit policy and the Qt 6 platform-theme plugin reach the live system only through hand-made symlinks (`/usr/lib/systemd/user/forest-session.target`, `/usr/lib/systemd/user/xdg-desktop-portal-forest.service`, `/usr/share/dbus-1/services/org.freedesktop.impl.portal.desktop.forest.service`, `/usr/share/xdg-desktop-portal/portals/forest.portal`, `/usr/libexec/xdg-desktop-portal-forest`, `/usr/share/polkit-1/actions/org.forest.login.policy`, `/usr/lib64/qt6/plugins/platformthemes/libforestplatformtheme.so`); a new file there needs one too.

Run unit tests, replayable fuzz targets, and invariant checks with:
```sh
ctest --test-dir build/Desktop-Debug --output-on-failure
```
An ASan+UBSan preset (`cmake --preset asan-ubsan && cmake --build --preset asan-ubsan && ctest --preset asan-ubsan`) is in `CMakePresets.json`, and Clang libFuzzer targets build with `-DFOREST_BUILD_FUZZERS=ON`. Build a single target with:
```sh
cmake --build build/Desktop-Debug --target forest-logout   # or any other target name
```

## Git Workflow

Same model in `forest` and `biome`:

- **Before starting any work:** update `develop` yourself (`git switch develop && git pull --ff-only`); don't wait for the user to pull merged PRs. If uncommitted changes or a diverged `develop` get in the way, ask rather than stashing or resetting.
- **Major changes:** branch off an up-to-date `develop`, implement and test there, push, and open a PR into `develop` (`gh pr create --base develop`). The user merges PRs — don't do that yourself.
- **Small tweaks** (roadmap/doc edits, other small standalone doc changes, a code change of a couple of lines): commit straight to `develop` and push — unless a PR is about to be opened, in which case put it on that branch instead.
- `master` only changes at a release (`develop` fast-forwarded into `master` and tagged, only once the user gives the go-ahead). Never commit directly to or PR against it.
- **Commit once a change is settled, not on every edit.** If you've asked the user to verify something or answer a question that could change the edit, leave it uncommitted until they reply. Then fold the follow-up into the same commit.

## Releases

See `docs/release-checklist.md` for everything to update when preparing a Forest + Biome release.

## Debian Packaging

`debian/` is kept in the repo for a possible return to Debian, but Fedora
(`packaging/forest.spec`) is the real target. When a change affects packaging
(new binaries or files, dependencies, man pages), update `debian/` alongside the
spec, best effort. Don't build or test Debian packages; leave `debian/changelog`
for release time.

## Architecture

Forest is a Qt6/C++ desktop environment for Linux (targets Fedora; Debian Trixie through 0.10.0). All UI is styled via QSS (Qt Style Sheets) — there is no QML anywhere in the project.

### Process Model

The desktop session runs as several independent processes:

- **`forest`** — the main process. Claims `org.forest` first (exits 0 if already owned), then loads app plugins and applies the global stylesheet. Restarted by `forest-session` (`SupervisedProcess`, backoff, min delay 1 s) unless it exits 0.
- **`forest-session`** — session manager. Launches autostart entries, and supervises `forest` and `forest-locker`. Launched once as a sibling process by Biome's crash-recovery supervisor (`biome --supervise -s`, exec'd by `startforest-wayland`) once the Wayland socket is ready, so it survives compositor restarts.
- **`forest-logout`** — standalone fullscreen dialog for power actions.
- **`forest-locker`** — idle/lock daemon supervised by `forest-session`: dim, display power, logind lock/sleep, `org.freedesktop.ScreenSaver`. Runs **`forest-lockscreen`** (`ext-session-lock-v1` + PAM) to lock. Split in two (like swayidle + swaylock) so a crashing lock UI can't leave the session stuck locked or the displays dark; the daemon respawns it. Deliberately no `org.forest.Locker`: locking goes only through logind `Session.Lock`, `org.freedesktop.ScreenSaver` and `loginctl lock-session`, so other lockers work with Forest and vice versa.
- **`forest-settings`** — standalone settings app. Loads every settings plugin in `<libdir>/forest/settings/` and shows their pages in a category tree. Single instance: owns `org.forest.Settings`; later launches forward their path and `XDG_ACTIVATION_TOKEN` to `OpenPage` and exit.
- **`xdg-desktop-portal-forest`** (`portal/`, installed to `<libexecdir>`) — D-Bus/systemd-activated `org.freedesktop.impl.portal.Settings` backend owning `org.freedesktop.impl.portal.desktop.forest`. Watches `Forest.conf` and serves `org.freedesktop.appearance` (`color-scheme`, arbitrary RGB `accent-color`, `contrast`) with live `SettingChanged` signals, stacked ahead of `gtk` via `Settings=forest;gtk` in `forest-portals.conf`.

There is a **two-tier plugin system** used by both `forest` and the panel.

### App Plugins (MODULE libs → `<libdir>/forest/`)

Loaded by the `forest` main process at startup via `pluginloader::load()` (`library/pluginutills/pluginloader.h`), which verifies the plugin's `Q_PLUGIN_METADATA` IID (`FOREST_APP_PLUGIN_IID`) before loading. Each implements `app_plugin_interface` (`library/pluginutills/app_plugin_interface.h`):

```cpp
virtual void setupPlug() = 0;
```

Current app plugins: `desktop-app`, `panel-app`, `services-app`.

Which plugins are loaded is controlled by `QSettings("Forest","Forest")` under the `plugins/` group. Plugin `.so` files follow the naming pattern `lib<name>-app.so`.

### Panel Plugins (MODULE libs → `<libdir>/forest/panel/`)

Loaded by `panel-app` at runtime via `pluginloader::load()` (`FOREST_PANEL_APPLET_FACTORY_IID`). Each plugin exports a singleton `PanelAppletFactory` (`panel/panel-library/panelpluginterface.h`) that creates an independent `PanelApplet` instance per `Panel.conf` entry. `Panel.conf` lists panel IDs in `panels`, with a group per panel holding its settings and `applets` array (applet `name` and unique, permanent `id`); read and write it only through `panelconfig.h`. `PanelHost` (the plugin and D-Bus object) shows a `Panel` (window, autohide, applets, context menu) for each, one per screen edge; `readPanels()` resolves two on the same edge. Its `reload()` compares by ID and touches only what changed, so applets keep their state unless they move to another panel. `create()` is:

```cpp
virtual PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) = 0;
```

`PanelAppletContext` passes the instance ID, panel edge/orientation, and the host-owned shared `ToplevelTracker` (used by `taskbar` and `deskswitch`) and `AppIndex` (used by `mainmenu` and `taskbar`). Applet info is JSON metadata (`Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "clock.json")`: `name`, optional booleans `settings`, `multiple` and `shrink`), read with `pluginloader::readMetadata()` so `panel-settings` never `dlopen`s applets. `panel-app` owns the right-click context menu ("Panel Settings", optional separator + "<Applet> Settings", then `PanelApplet::populateContextMenu()`), and `GeometryManager` tags each panel's toplevel shell with its `Qt::Edge` (`setPanelEdge()`/`panelEdge()`) so `panelAnchor()` anchors popups per panel without reading `Panel.conf`. Applets with fixed D-Bus paths (`mainmenu`, `clipboard`) register their D-Bus object on the factory while at least one instance is alive.

Separators and stretchers are items built into the panel (`panelconfig::isBuiltIn()`). Applets are always their `sizeHint()` long, except that ones with `"shrink": true` (the taskbar) go down to `minimumSizeHint()` when the panel is full; stretchers share the free space. A panel's surface always spans its edge: one that fits its contents only shrinks the `#panel` frame in it, and `GeometryManager::set_extent()` limits the input region to that. It still reserves the whole edge, as layer-shell can't reserve part of one. Where two panels meet, Biome gives the corner to the one listed first in `panels`.

On left and right panels, `#panel` has the property `orientation="vertical"`, which sets their baseline thickness and restyles applets (`#panel[orientation="vertical"] #panelButton`). A panel's thickness is the larger of the theme's baseline (`min-height`/`min-width`, with no `max-` cap) and its applets' `sizeHint()`s, so applets that show changing text (`clock`, `sensors`) reserve their widest text to avoid jittering the panel. Applets follow `onPanelEdgeChanged()`: lay out children along the panel, and put text on several short lines rather than one long one. A panel with its own `size` or `text_size` sets a scaled `forest.css` + `shared.css` on `#panel` (leaving unparented popups, menus and tooltips at the global size) and passes its scale to applets via `PanelAppletContext::panelScale` and `onPanelScaleChanged()` for C++-computed sizes.

For a tooltip on the panel, an applet just calls `setToolTip()`: `PanelTooltip` (`panel-app`) shows it for anything on a panel, one for all of them so it moves between applets at once. Widgets in popups still get Qt's.

Applets are single-instance, across all panels, unless their metadata says `"multiple": true`. A multiple one keeps each instance's settings in `~/.config/Forest/panel/<id>.conf` (`panelconfig::instanceSettings(id)`), deleted when the applet or its panel is removed, after `reload()` returns so a live applet can't write it back (never just because `Panel.conf` doesn't mention it: that may be damaged); single ones have a file per type.

Settings pages of panels and applets are modules implementing `panel_page_interface` (`FOREST_PANEL_PAGE_IID`), which create one page per instance on request. An applet's is a separate `<applet>-settings` module (`forest_add_applet_settings()` in `cmake/ForestDeps.cmake`) sharing keys with the applet through `<applet>config.h`; its JSON names the `applet` instead of a path. Parent everything a page needs to the page: `SettingsManager::sync_panel_pages()` adds, moves and deletes them live as `Panel.conf` changes. `panelpages.h` turns `Panel.conf` + metadata into the page list (`panels/<panel-id>/<applet-id>`; `panels` itself lists the panels, and is both a category and a page), for both Forest Settings and the main menu's search. After saving, `SettingsBinder::for_applet()` calls `org.forest.panel.reloadapplet` on `/org/forest/panel` with the instance ID, which runs that applet's `reloadSettings()`.

### Menus

All menus are `QMenu`, styled by the theme's `QMenu` rules. Qt can't place popups off layer surfaces (it thinks the panel/desktop sit at (0,0)), so open them via `popupMenuOnLauncher()` (`panelanchor.h`, panel launchers) or `menuanchor::anchorMenuAtPoint()` (`library/menuanchor`), never a bare `popup(pos)`. `menuanchor::MenuFilter`, installed app-wide in `forest.cpp`, handles translucency and submenu placement.

### Settings Plugins

MODULE libs → `<libdir>/forest/settings/`, all loaded (no config entry; panel and applet pages work differently, see above). Each implements `settings_plugin_interface` (`library/pluginutills/settings_plugin_interface.h`), returning a flat list of `settings_page`s. Page titles, icons, order and search keywords live in the plugin's JSON metadata (`FILE "desktopsettings.json"`, matched to `settings_page`s by path), so the main menu can search them without loading plugins. A page's path (`desktop/icons`) places it: the first segment is a category ID from the table in `library/pluginutills/settingspageinfo.h`, the rest its parent page. Paths double as deep links (`forest-settings desktop/icons`). Pages load/save controls with `SettingsBinder` (`settings/widgets`) against keys + defaults from a shared `<component>config.h`; rows follow their control's `setVisible` / `setEnabled`.

**Compositor-specific settings are hidden elsewhere.** Forest must keep working on other compositors, so any setting that only works with Biome (or another specific compositor) is shown only while that compositor is running and offers it, detected at runtime (a Wayland global or bus name, not an installed file), and nothing may fail without it. Example: the Hotkeys page's "Windows and workspaces" section (`compositorkeys::load()`).

### Theming System

Themes live in `/usr/share/forest/themes/<ThemeName>/`. Each theme has:
- `theme.conf` — declares `name`, `description`, `hidden`, optionally `parent_themes` (comma-separated list), and a `[Palette]` group
- Per-component CSS files: `forest.css` (the `forest` process), `settings.css`, `login.css` (greeter + lockscreen), `logout.css`, `biome.css` (Biome decorations/switcher), plus `shared.css`, appended for every Forest process and Biome (menus etc.)

Parsing the theme format (`parent_themes` chain, `[Palette]` → `QPalette`, per-layer CSS concatenation) lives in the header-only `library/forest-theme` (`foresttheme.h`), installed as the `ForestTheme` CMake package (`forest-theme-devel`) so Biome builds against the same code; add new palette keys there. `fstyleloader` wraps it with Forest's specifics (QSettings theme lookup, `ForestOutlineStyle`).

`fstyleloader::apply("componentname")` (in `library/fstyleloader/fstyleloader.h`) sets `ForestOutlineStyle`, the palette, and the concatenated `<component>.css` + `shared.css`. The active theme is read from `QSettings("Forest","Forest")` key `theme`. `forest-screenshot` applies only the palette (`applypalette()`), no QSS.

Theme inheritance example — "Round-Dark" has `parent_themes=base,base-rounded,base-dark`, so it loads `base/forest.css` → `base-rounded/forest.css` → `base-dark/forest.css` → `Round-Dark/forest.css`, then `base/shared.css` → … → `Round-Dark/shared.css`. Files are the outer loop, so every layer's `shared.css` comes after every layer's component CSS: a later layer can't override a parent's `shared.css` rule from its component file. Adding a new component means adding a `<component>.css` to `base/` (and overrides in variant themes as needed).

Biome reads the same layers (`biome.css` + `shared.css`) through `etc/biome/conf.d/50-forest.conf.in` (`[Theme] dir/name`); the theme page also writes `[Theme] name` and `accent` to the user's `Biome.conf` so decorations and highlights follow live.

Cross-toolkit colors, icons, and fonts: `platformtheme/` builds a Qt 6 `QPlatformTheme` plugin (`libforestplatformtheme.so`, `QT_QPA_PLATFORMTHEME=forest`) that reads `Forest.conf` (`theme`, `accent_color`, `icon_theme`, `[fonts]`) + `foresttheme` and live-reloads palette, `colorScheme()`, `QPalette::Accent`, fonts and icon theme across Qt 6 apps via `QFileSystemWatcher`. `portal/` (`xdg-desktop-portal-forest`) exposes `org.freedesktop.appearance` (`color-scheme`, arbitrary RGB `accent-color`, `contrast`) via `org.freedesktop.impl.portal.Settings` (`Settings=forest;gtk`), and `library/fstyleloader/toolkitsync.h` syncs the same settings to GTK/Flatpaks via `gsettings` (`org.gnome.desktop.interface`) and `settings.ini` / `.gtkrc-2.0`.

Themes are selected from user-visible themes (those without `hidden=True`): `Circle-Dark`, `Circle-Light`, `Round-Dark`, `Round-Light`.

### DBus

`forest` owns `org.forest` on the session bus. Every Forest D-Bus object registers with `ExportScriptableSlots` (plus `ExportScriptableSignals` where signals exist) and an explicit `Q_CLASSINFO("D-Bus Interface", ...)`, marking only intentional API slots/signals `Q_SCRIPTABLE`. All endpoints (service, path, interface) live in `library/forestbus/forestbus.h` (`forestbus::*`): `/org/forest` (`org.forest`), `/org/forest/desktop` (`org.forest.desktop`), `/org/forest/panel` (`org.forest.panel`, plus `/mainmenu`, `/clipboard` on `org.forest.panel.*`), `/org/forest/hotkeys` (`org.forest.hotkeys`), `/org/forest/showdesktop` (`org.forest.showdesktop`), `/org/forest/displays` (`org.forest.displays`), `/org/forest/brightness` (`org.forest.brightness`), `/org/forest/nightlight` (`org.forest.nightlight`), `/org/forest/mounts` (`org.forest.mounts`), `/org/forest/volume` (`org.forest.volume`), and `/org/forest/clipboard` (`org.forest.clipboard`), alongside standalone services `org.forest.Settings` and `org.forest.DisplayPower`. The `taskbar` applet also owns `com.canonical.Unity` while loaded, for apps' `LauncherEntry` counts and progress. Callers use `forestbus::callAsync()` / `forestbus::methodCall()` / `forestbus::connectSignal()` (no `QDBusInterface`, avoiding synchronous introspection).

### Shared Libraries (static, built first)

All in `library/` (except `panel-library`). They're linked into each plugin module separately, so a "singleton" in one is one per module, not per process:
- **`forest-theme`** — header-only theme format parser, installed for Biome (see Theming System)
- **`forestbus`** — header-only Forest session D-Bus endpoint constants and async call/signal helpers (`forestbus.h`)
- **`fstyleloader`** — theme CSS loading (header-only implementation in `.h`)
- **`flogger`** — logging setup; call `FLogger::install("appname")` at startup
- **`waylandutil`** — header-only Wayland extension teardown (`releaseExtension`) and per-module leaked singleton (`global<T>`) helpers
- **`colorconfig`** — tolerant `#AARRGGBB` / legacy color parsing and `QSettings` read/write helpers
- **`screentracker`** — `ScreenTracker` (debounced screen-change tracking + `primary()` screen policy)
- **`signalutil`** — header-only POSIX `signalfd` event-loop helpers (`block`, `watch`)
- **`wallpaper`** — shared wallpaper config, rendering, slideshow `WallpaperSource`, and `WallpaperView` widget (used by desktop, greeter, lockscreen, and settings)
- **`pluginutills`** — app plugin path resolution, shared IID-checking `pluginloader` helper, app/settings plugin interfaces
- **`menuanchor`** — xdg_positioner placement for `QMenu`s (see Menus above)
- **`toplevels`** — wlr-foreign-toplevel, ext-foreign-toplevel-list and ext-workspace clients, `WorkspaceTracker` (ext-workspace + `org.biome.Workspaces`, keyed by workspace `id`), `ToplevelTracker` (open windows + which are on the active workspace), and `ToplevelCapture`/`ScreenGrab` (ext-image-copy-capture window and output capture)
- **`activation`** — xdg-activation client (`XdgActivation`): launch programs with a token so they can raise an existing window. `QMenu` actions need `watch()`; custom popups call `request()` before hiding. Create the instance at startup (binds asynchronously)
- **`appindex`** — `AppIndex`: installed apps keyed by desktop file ID (XDG precedence, debounced watching) and window `app_id` → desktop ID/icon matching; applets use the host-owned instance, never their own. `AppUsage`: launch frecency by desktop ID in `$XDG_STATE_HOME/forest/app-usage` (one instance per process, owned by the `mainmenu` factory). `IconWatcher`: notices icons added to the icon directories; `panel-app` forwards it to `AppIndex::changed()`, so applets refresh app icons on that signal
- **`outputs`** — wlr-output-management client (`OutputManager`), display profiles (`DisplayProfiles`, `Displays.conf`) and layout fixups; see `docs/development-notes.md` → Display settings
- **`hotkeyconfig`** — parse/format of `[hotkeys]` `DBUS:` actions, plus the Hotkeys page's built-in actions; `compositorkeys.h` reads and rebinds the running compositor's own hotkeys, described by `<datadir>/compositor-keybindings/*.json` (format in Biome's architecture-notes)
- **`idlepower`** — `IdleTimers` (ext-idle-notify) and `DisplayPower` (wlr-output-power-management), used by `forest-locker` and `forest-greeter`
- **`layeroverlay`** — solid-colour layer-shell overlays (startup black, locker/logout dim) without a `QWindow`
- **`sessionlock`** — ext-session-lock-v1 shell integration (lockscreen)
- **`loginui`** — greeter/lockscreen widgets (`PasswordForm`, `ScreenSet`, wallpaper, avatar)
- **`fileops`** — threaded copy/move/delete/trash with conflict dialogs (desktop)
- **`mounts`** — `MountItem` / `MountsConfig` (`Mounts.conf`) JSON codecs and URI helpers (shared by `services-app`, the `devices` panel plugin, and `system-settings`)
- **`volume`** (`volume_shared`) — `VolumeState` JSON codec and config keys (shared by `services-app`, the `volume` panel plugin, and `volume-settings`)
- **`clipboard`** (`clipboard_shared`) — `ClipboardItem` JSON codec and config keys (shared by `services-app`, the `clipboard` panel plugin, and `clipboard-settings`)
- **`sessionenv`** — per-display activation-environment ownership marker (`$XDG_RUNTIME_DIR/forest-session-env.<display>`), atomic `~/.icons/default/index.theme` I/O, and live `XCURSOR_THEME`/`XCURSOR_SIZE` sync to D-Bus, systemd, and child launcher environments
- **`gpumetrics`** — shared GPU discovery and telemetry helper (AMD `amdgpu` sysfs/hwmon, NVIDIA `dlopen`'d NVML, best-effort Intel `xe`/`i915` DRM queries + `fdinfo`, runtime-PM aware) used by `gpumonitor` and `vrammonitor`
- **`settingsupgrade`** — `SettingsUpgradeManager`: versioned config migrations for both live `~/.config/Forest/` and isolated directories (desktop profile upgrades)
- **`profiles`** — `desktopprofiles` (save, upgrade, validate, apply, diff, and undo desktop profiles under `/usr/share/forest/profiles/` and `$XDG_DATA_HOME/forest/profiles/`) and `themeapply` (shared Biome/toolkit/stylesheet live-apply helpers)
- **`panel-library`** (`panel/panel-library`) — shared widgets and interfaces for panel plugins (`PanelApplet`/`PanelAppletFactory`, `panelbutton`, `popup`, `popupscale`, `popupwidgets`, `panelanchor`, `styleproperties`, `graphwidget`, `graphmonitor`). Its header-only `panelconfig` target has just `panelconfig.h` and `panelpages.h`, for code outside the panel

Helper CMake functions in `cmake/ForestDeps.cmake` (`forest_add_app_plugin`, `forest_add_panel_applet`, `forest_add_settings_plugin`, `forest_add_applet_settings`, `forest_generate_wayland_protocol_client`) declare plugin modules and Wayland protocol bindings; internal libraries export `PUBLIC`/`INTERFACE` include directories so targets link them directly.

### Install Layout

Mirrors the final system layout under `build/`:
- Executables → `usr/bin/`
- App/service plugins → `usr/lib64/forest/`
- Panel plugins → `usr/lib64/forest/panel/`
- Settings plugins → `usr/lib64/forest/settings/`
- Config → `etc/forest/`
- Data/themes/wallpapers → `usr/share/forest/`

### Settings Storage & Upgrades

All components use `QSettings("Forest", "Forest")` (or component files like `Panel.conf`, `Session.conf`, `panel/<id>.conf`) under `~/.config/Forest/`.

- **Prefer `SettingsUpgradeManager` over legacy fallbacks:** when a config schema changes, migrate existing user files once in `library/settingsupgrade/settings_upgrade_manager.cpp` rather than leaving legacy-format fallback paths in runtime readers or settings pages.
- **How to add an upgrade during development:** register `upgrade_X_Y_Z()` for the next target release, keep it idempotent, and bump `project(forest VERSION …)` in `CMakeLists.txt` to that target version right away (if not already) so dev/staging builds run it immediately; `Forest.conf.in`'s `version=` and the About page follow it (`check.docs_versions` permits `CMakeLists.txt` to lead the spec and README while `docs/changelog.md` has `* Unreleased`). If later commits in the same release add more steps to `upgrade_X_Y_Z()`, lower `version=` in local `~/.config/Forest/Forest.conf` to re-run it.
