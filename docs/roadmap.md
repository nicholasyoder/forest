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

- **WM hotkeys in Hotkeys settings (needs design with Biome 0.8.0).** Make
  window-management hotkeys (snapping, maximize, close, window menu) visible
  and configurable in Forest's Hotkeys page without breaking decoupling.
- **Functional/service test suites & release tooling**
  ([detail](testing-and-diagnostics.md#5-service-harnesses--release-tooling-0160)).
  Private PipeWire fixture for `PulseAudioEngine`, fake UPower/SNI/Polkitd on
  `PrivateBus`, `forest-settings` offscreen plugin smoke test, and a two-repo
  `release-prep.py` helper for `docs/release-checklist.md`.

## 0.17.0 — UI size & desktop profiles (with Biome 0.9.0)

UI size ([design](ui-size-and-profiles.md#ui-size)): one setting that scales icons,
padding, corners and text together, with the theme's CSS as the baseline. In order:

- **Theme scaling.** Size and text size parameters in `foresttheme`, with `fixed()`,
  `scaled()` and `max()` for themes, unit tests and theme checks. No visible change.
- **Panel thickness from contents.** Same baseline thickness for vertical and
  horizontal panels, growing when an applet needs more room.
- **Size per panel.** Size and text size on each panel's settings page, applied live,
  including the sizes applets set in C++.
- **Popup sizes to the theme.** Move sizes hard-coded in the panel popups to QSS or a
  shared helper. No visible change; can be done a few popups at a time.
- **Global UI size.** Size and text size on the Appearance pages, for panels, popups,
  menus, notifications, Forest's other windows and Biome's decorations.

Desktop profiles ([design](ui-size-and-profiles.md#desktop-profiles)), in order:

- **Save and switch profiles.** Save the current look and panel layout, and switch
  between saved ones, with undo. Includes upgrading older profiles.
- **Ready-made profiles.** A few starting points using existing settings.

## 0.18.0 — input settings, desktop widgets & hot corners

- **Keyboard settings page.** Layouts, variants, XKB options (Caps/Compose),
  repeat rate/delay, and an interactive `libxkbcommon` keycap preview widget,
  backed by Biome's `[Keyboard]` live reload.
- **Mouse & touchpad settings page.** Tap-to-click, tap-and-drag, click method,
  two-finger/edge and natural scrolling, disable-while-typing, pointer speed
  and acceleration profile, backed by Biome's `[Touchpad]` (and future mouse)
  live reload.
- **Systray overflow drawer.** Ordered visible-icon list + `^` overflow drawer
  popup, with `NeedsAttention` auto-promotion and per-item hide/show menu
  entries.
- **Desktop widgets (#54).** Windows 7-style gadgets (analog clock, resource
  monitor, weather) on a layer-shell surface with a panel toggle.
- **Hot corners.** Small layer-shell corner surfaces with configurable actions
  (show desktop, open menu, run command, task view).

## Later (unscheduled)

- **Closer ready-made profiles.** True centring of applets on a panel (stretchers
  only centre between equally long sides), and window buttons on the left (with
  Biome).
- **Wide applets on vertical panels.** Make the clock, graphs etc. narrower there, or
  limit an applet to horizontal panels through its metadata.
- **Directory menu.** Panel plugin browsing a folder as cascading `QMenu`s.
- **Panels on other screens (needs design).** Choose a screen per panel instead
  of always the primary one. Probably has to be stored per display profile;
  decide what happens to a panel whose screen is disconnected.
- **Quicklaunch settings page.** Add, remove and reorder launchers there, instead
  of only by dragging from the main menu.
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
- **Decouple battery alerts from the panel applet.** Move low/critical battery
  notification policy out of `batterymonitor` into services so removing the
  applet from the panel doesn't silence warnings.
- **Network manager plugin.** The old `nmcontrol` stub is gone; a real plugin
  would start fresh (connection status, Wi-Fi list/connect, wired/VPN
  toggles). Low priority while `nm-applet` works fine.
- **Task view.** Overview of open windows (and workspaces) with live
  thumbnails via `ToplevelCapture` in `library/toplevels`.
- **Session save/restore (needs research).** Relaunch open apps at logout by
  matching foreign-toplevel `app_id`s to `.desktop` entries until a standard
  Wayland session-management protocol settles.
- **Greeter theme.** Store theme choice in `/etc/forest/Login.conf` via
  `forest-login-helper` + polkit so `forest-greeter` matches the chosen theme.
- **Configurable greeter display-off timeout.** Fixed at 5 minutes
  (`DisplayOffTimeoutMs` in `greeter.cpp`); store it in
  `/etc/forest/Login.conf` with a control on the Login settings page.
- **Per-user lockscreen wallpaper.** Decide whether users should be able to
  override the system-wide login wallpaper on their lockscreen.
- **Laptop lid switch.** Disable internal panel on lid close when an external
  display is connected (decide whether Biome handles `SW_LID` directly or
  Forest's displays service handles logind `LidClosed`). Wait for a laptop
  target.
- **Workspaces beyond Biome's model (decoupling).** Handle per-output
  `ext-workspace` groups in `deskswitch`/`taskbar`, and replace the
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
