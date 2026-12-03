# Forest Roadmap

Forward-looking, Forest-specific work, grouped by target release. Releases are
meant to be small and frequent: one or two major items plus a few easy ones
each, ordered by how urgently they're needed. Release assignments are a plan,
not a commitment: move items between releases freely as priorities change.
Several items are paired with protocol or compositor work in Biome
(`biome/docs/roadmap.md`, same release-grouped layout; companion Biome
releases are noted per heading below).

Kept at bullet-list altitude deliberately: when a feature needs detailed notes
ahead of implementation, put them in `docs/<topic>.md` and link from here
rather than turning this file into a spec. Small fixes don't need a doc.

## 0.14.0 — fixes, hardening & testing (with Biome 0.6.0)

- **Capture & screenshot fixes.** Override
  `ext_image_copy_capture_frame_v1_transform` in `library/toplevels`
  `CaptureFrame` so captures on rotated/flipped monitors are upright; add
  buffer-size overflow and mid-flight constraint-change checks; round
  fractional-scale crop endpoints independently and guard empty `QRect`s;
  save screenshots atomically via `QSaveFile` with `0600` permissions (plus
  `image-path` and open-action notification hints).
- **Login & lockscreen clock legibility.** Paint a blurred copy of the clock
  text behind `#loginClock` in the opposite colour (matching the `shadowof()`
  approach in `desktop/desktop-app/desktopview.cpp`) so the clock stays
  readable against any wallpaper regardless of light/dark theme polarity.
- **Session & lockscreen hardening.** Switch `forest-session` from
  `QApplication` to `QCoreApplication` (immune to Wayland disconnects); start
  `forest-session.target` after `WAYLAND_DISPLAY` exists and import `DISPLAY`
  with a VT-conflict guard; disable core dumps and ptrace in
  `forest-lockscreen` (`RLIMIT_CORE=0`, `/proc/self/coredump_filter=0`, and
  `prctl(PR_SET_DUMPABLE, 0)` called **after** the initial Wayland registry
  roundtrip so Biome's fail-closed sandbox check still trusts it).
- **Atomic fileops replacement & eject safety.** Stage every copy via
  `mkostemp`/`mkdtemp` with `fdatasync`/`syncfs` and swap type-replacing
  directories atomically via `renameat2(..., RENAME_EXCHANGE)` instead of
  deleting the destination first (`filejob.cpp`); coordinate shared `flock`
  transfer locks between `library/fileops` and `services-app/mounts` so
  removable drives cannot be ejected mid-copy.
- **Battery, systray, polkit & contrast bugfixes.**
  - Accept Bluetooth headsets reporting `IsPresent=false` in
    `batterymonitor`'s `upowerbackend`, key peripheral alerts by
    `vendor+serial` / `nativePath` instead of transient D-Bus path, and only
    rearm on charging or normal-level reconnect to stop voltage-bounce spam.
  - Replace `systray` `trayicon.cpp`'s unbounded static `QHash` with a bounded
    cache, decode only the single best icon size ≤ 64 px, and fall back to
    opening the item's menu when `Activate()` returns a D-Bus error.
  - Cap `polkitagent` silent PAM failures (retry at most once if
    `sessionCompleted(false)` fires with no user input, keeping `polkit-qt6`).
  - Replace the rough BT.601 luma cutoff in `foresttheme::highlightedTextFor()`
    with exact WCAG relative luminance contrast.
- **Memory & capture hygiene.** Set `mallopt(M_ARENA_MAX, 2)` and call
  `malloc_trim(0)` after startup; virtualize `ClipboardPopup` on `QListView` +
  bounded pixmap cache instead of rebuilding every row widget; release idle
  popup Wayland SHM backing stores after a hidden timer; throttle/damage-gate
  `windowlist` `imagepopup` captures instead of polling 15 fps on static
  windows.
- **Unit tests, fuzzing, invariant checks & `forest-report`**
  ([detail](testing-and-diagnostics.md)). Add `enable_testing()`,
  `forest/tests/` for pure-logic `library/` modules, `%check` in
  `forest.spec`, deterministic replayable fuzzers (`notifications`,
  `forest-theme`, `hotkeyconfig`, codecs), a QSS selector/theme contract
  check against Biome, `LINKER:-z,relro,-z,now` + `CMAKE_EXPORT_COMPILE_COMMANDS`,
  a session header in `startforest-wayland` with 4–8 MiB `FLogger` rotation,
  and a ~350-line stdlib-Python `forest-report` diagnostic bundler with
  privacy redaction.

## 0.15.0 — crash recovery, appearance & display polish (with Biome 0.7.0)

- **Compositor crash recovery integration.** Align `forest-session` (sibling
  process to `biome --supervise`), `forest-locker` / `forest-lockscreen`
  (unset `QT_WAYLAND_RECONNECT`, preserve `PR_SET_PDEATHSIG`), and an atomic
  post-crash recovery notification (claimed via atomic rename only after
  unlock, linking to logs / `forest-report`).
- **Live cursor reload & nominal size snapping.** Push `XCURSOR_THEME` and
  `XCURSOR_SIZE` to D-Bus `UpdateActivationEnvironment`, systemd
  `SetEnvironment` (gated by a per-display session marker so nested sessions
  never clobber the host), and child app launcher environments; parse Xcursor
  binary TOCs in `cursorthemesettings` so the size picker steps only through
  nominal sizes the theme actually ships.
- **System Fonts settings page (`Appearance → Fonts`).** Replace the
  hardcoded `DejaVu Sans 10` / `JetBrains Mono 10` in `ForestPlatformTheme`
  with `Forest.conf` keys, synced live to Qt 6 apps, Biome titlebars (already
  hooked to `QEvent::ThemeChange`), and GTK (`gsettings` + `settings.ini`).
- **Theme preview cards, Undo toast & smart dark/light icon pairing.** Add
  painted theme preview cards and a hover-pausing Undo bar to
  `Appearance → Theme`; optionally resolve `<IconTheme>-Dark` /
  `<IconTheme>-Light` variants when switching dark/light Forest themes while
  being careful not to break themes (like Papirus) whose symbolic icons
  already recolour automatically via `ForestIconEngine`.
- **Display layout neighbor-preserving repositioner.** When changing
  resolution, scale, or rotation in Displays settings, preserve facing edges
  and alignment with neighboring outputs using wlroots' exact truncated
  logical size, and omit unchanged scale/transform/position when re-enabling
  a disabled head so the compositor restores remembered settings.
- **Forest Settings portal backend.** Implement
  `org.freedesktop.impl.portal.Settings` exposing `org.freedesktop.appearance`
  (`color-scheme`, arbitrary RGB `accent-color`, `contrast`) from
  `Forest.conf`, wired via `Settings=forest` in `forest-portals.conf`, so
  GTK 4 / libadwaita / Flatpak apps and browsers follow custom accent colours.

## 0.16.0 — panel overhaul, WM hotkeys & service tests (with Biome 0.8.0)

- **Library, CMake & config-list cleanup**
  ([detail](review-2026-11.md#library-cleanup),
  [record-lists](review-2026-11.md#record-lists)). Wayland extension teardown,
  break up `miscutills`, CMake helpers, and migrate hand-numbered `item-NNNN`
  QSettings groups to `beginWriteArray`. Best landed ahead of `applet-api-v4`.
- **Multi-instance applet API** ([detail](review-2026-11.md#applet-api-v4)).
  Applet factory, applet names in `Panel.conf`, "Add applet", host-owned
  context menus, per-panel edge context. Prerequisite for multiple panels.
- **Main menu app index** ([detail](review-2026-11.md#app-index),
  [design notes](panel-overhaul-notes.md#app-index)). Spec-compliant XDG
  desktop-ID precedence (`seen` before `Hidden`), debounced recursive/file
  watching, 10-tier accent-forgiving search with `Exec=` unwrapping, O(1)
  frecency, same-name disambiguation, IME-safe search focus, `QListView` +
  minimal diffing, and multi-source search (Settings pages, open windows,
  calculator). Prerequisite for the combined taskbar.
- **Combined taskbar and quicklaunch** (#55,
  [design notes](panel-overhaul-notes.md#combined-taskbar)). Pinned launchers
  merging with running windows via the shared `AppIndex` 4-stage `app_id`
  matcher, source/per-panel filtered proxy model, standard
  `zwlr_foreign_toplevel_handle_v1` `parent`/`output_enter`/`set_rectangle`,
  `com.canonical.Unity.LauncherEntry` badges/progress, drag-hover
  spring-loading, and jump lists.
- **Multiple panels (#53), vertical/multi-edge panels & panel tooltips**
  ([design notes](panel-overhaul-notes.md#multi-edge-panels-and-tooltips)).
  Simultaneous panels on any edge, vertical clock & indicator layout, and a
  shared `PanelTooltip` anchored via `xdg_positioner`.
- **Directory menu & hot corners.** Panel plugin browsing a folder as
  cascading `QMenu`s; small layer-shell corner surfaces with configurable
  actions (show desktop, open menu, run command, task view).
- **WM hotkeys in Hotkeys settings (needs design with Biome 0.8.0).** Make
  window-management hotkeys (snapping, maximize, close, window menu) visible
  and configurable in Forest's Hotkeys page without breaking decoupling.
- **Functional/service test suites & release tooling**
  ([detail](testing-and-diagnostics.md#5-service-harnesses--release-tooling-0160)).
  Private PipeWire fixture for `PulseAudioEngine`, fake UPower/SNI/Polkitd on
  `PrivateBus`, `forest-settings` offscreen plugin smoke test, and a two-repo
  `release-prep.py` helper for `docs/release-checklist.md`.

## Later (unscheduled)

- **Keyboard settings page.** Layouts, variants, XKB options (Caps/Compose),
  repeat rate/delay, and an interactive `libxkbcommon` keycap preview widget,
  backed by Biome's `[Keyboard]` live reload.
- **Do Not Disturb & screen-sharing indicator.** Composable
  `userDnd || autoDndWhileSharing` toggle in notifications, plus a panel
  indicator detecting portal screen sharing (Firefox/Discord/OBS) via PipeWire
  `xdpw-stream-*` links with zero Biome changes.
- **Desktop icon polish.** Freedesktop thumbnail cache (~110 lines, 2-thread
  `QThreadPool`, sharing `$XDG_CACHE_HOME/thumbnails` with file managers),
  30-step `Ctrl+Z` Undo stack for desktop file ops, `~/Templates` ("New →"
  submenu), and "Copy as path".
- **Wallpaper-derived accent colour.** Optional "From wallpaper" accent source
  (Wu+Celebi colour quantizer on downscaled wallpaper decode feeding
  `Forest.conf` `accent_color`).
- **Native Bluetooth.** Standalone BlueZ session daemon + panel/settings UI
  (logind `Active`/`LockedHint` agent handling, per-adapter rfkill unblock,
  bounded discovery lease). Low priority while `blueman-applet` works fine.
- **Per-app volume streams & audio card profiles.** Extend `PulseAudioEngine`
  (`libpulse`, no backend rewrite) with per-app playback/recording streams,
  Bluetooth codec/profile switching, hardware-mixer grid tolerance, and
  optional taskbar-button scroll-wheel per-app volume.
- **Systray overflow drawer.** Ordered visible-icon list + `^` overflow drawer
  popup, with `NeedsAttention` auto-promotion and per-item hide/show menu
  entries.
- **Decouple battery alerts from the panel applet.** Move low/critical battery
  notification policy out of `batterymonitor` into services so removing the
  applet from the panel doesn't silence warnings.
- **Network manager plugin.** The old `nmcontrol` stub is gone; a real plugin
  would start fresh (connection status, Wi-Fi list/connect, wired/VPN
  toggles). Low priority while `nm-applet` works fine.
- **Task view.** Overview of open windows (and workspaces) with live
  thumbnails via `ToplevelCapture` in `library/toplevels`.
- **Desktop widgets (#54).** Windows 7-style gadgets (analog clock, resource
  monitor, weather) on a layer-shell surface with a panel toggle.
- **Session save/restore (needs research).** Relaunch open apps at logout by
  matching foreign-toplevel `app_id`s to `.desktop` entries until a standard
  Wayland session-management protocol settles.
- **Greeter theme.** Store theme choice in `/etc/forest/Login.conf` via
  `forest-login-helper` + polkit so `forest-greeter` matches the chosen theme.
- **Per-user lockscreen wallpaper.** Decide whether users should be able to
  override the system-wide login wallpaper on their lockscreen.
- **Laptop lid switch.** Disable internal panel on lid close when an external
  display is connected (decide whether Biome handles `SW_LID` directly or
  Forest's displays service handles logind `LidClosed`). Wait for a laptop
  target.
- **Workspaces beyond Biome's model (decoupling).** Handle per-output
  `ext-workspace` groups in `deskswitch`/`windowlist`, and replace the
  Biome-only `org.biome.Workspaces` bridge if a standard toplevel↔workspace
  protocol lands.
- **Hotkey-opened popups on other compositors.** Portable fallback (e.g.
  `exclusive` layer surface) for compositors that ignore `xdg-activation` on
  `xdg_popup`s.
- **Package management page in `forest-settings`.** Native Wayland
  browse/install/update UI over PackageKit (`libpackagekitqt6`).
- **Session services outside the applet process (needs decision;
  [detail](review-2026-11.md#services-process)).** Only two in-process ties
  remain (`forestStartupOverlay` in `notify.cpp` and `hotkeysChanged` inside
  `services.cpp`), so extraction to `forest-services` is straightforward if
  applet isolation becomes a priority.
- **Fingerprint unlock (low priority).** Parallel password and `pam_fprintd`
  conversations so fingerprint wait doesn't block typing.
