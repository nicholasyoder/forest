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

## 0.16.0 — panel overhaul, WM hotkeys & service tests (with Biome 0.8.0)

- **Combined taskbar** (#55,
  [design notes](panel-overhaul-notes.md#combined-taskbar)). New `taskbar`
  applet merging pinned launchers with open windows: labelled buttons by
  default, grouped icons as a setting, every state themeable from QSS. Built
  alongside `windowlist`, which it replaces (including in the default config)
  once tested; `quicklaunch` stays. One session and PR per step, in order,
  except that the switch-over only needs the first three:
  - **Model.** Shared pins + windows model keyed by app, with per-panel
    filtered views, MRU tracking, `Taskbar.conf` pins, and `parent` in
    `library/toplevels`. Unit tests, no UI.
  - **Labelled applet.** `taskbar` plugin with the button widgets, all QSS
    state properties and base theme styles, click/middle-click behaviour,
    window context menu, and shrinking when full. Added by hand in panel
    settings.
  - **Pinning, reordering & settings.** Pin/unpin from the button menu, main
    menu and `.desktop` drops; drag reordering; `[Desktop Action]` entries;
    `windowlist`'s hover preview; settings page with the other-workspaces
    option.
  - **Grouped icons.** Grouped layout and its setting, group context menu, and
    the preview strip with keyboard control and title-list fallback.
  - **Badges & progress.** `com.canonical.Unity.LauncherEntry` count, progress
    and `urgent`.
  - **Drag-hover raise & recent files.**
  - **Switch-over.** After daily use: new default `Panel.conf`, settings
    upgrade from `windowlist`, then delete `windowlist`.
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
- **Mouse & touchpad settings page.** Tap-to-click, tap-and-drag, click method,
  two-finger/edge and natural scrolling, disable-while-typing, pointer speed
  and acceleration profile, backed by Biome's `[Touchpad]` (and future mouse)
  live reload.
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
- **Theme preview cards.** Visual preview cards on `Appearance → Theme`.
  Deferred until more themes exist: procedurally painting cards in
  `forest-settings` from `[Palette]` drifts from actual per-theme QSS rules
  (highlight placement, titlebar/panel styling), while offscreen QSS rendering
  at thumbnail scale or per-theme preview assets bring maintenance/fidelity
  tradeoffs.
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
- **Drop Qt private APIs where possible.** Private-API users must be rebuilt
  on every Qt minor bump (6.11 → 6.12 broke every binary). Check which
  `QtWaylandClient`/`QtGui` private uses (wl_surface/wl_shm/wl_output access,
  shell integration, Caps Lock state) have public `QNativeInterface` or
  `QPlatformNativeInterface` replacements; the platform theme plugin will stay
  private, so pin the RPM to the exact Qt build regardless.
- **Fingerprint unlock (low priority).** Parallel password and `pam_fprintd`
  conversations so fingerprint wait doesn't block typing.
