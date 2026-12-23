# Development Notes

## Releases

See `docs/release-checklist.md`.

## Compositor crash recovery

`startforest-wayland` launches `biome --supervise -s /usr/bin/forest-session` so
Biome's supervisor holds the Wayland socket across compositor crashes and runs
`forest-session` once as a sibling process with `QT_WAYLAND_RECONNECT=1`.

- `forest-locker`, `forest-lockscreen`, and `forest-logout` unset
  `QT_WAYLAND_RECONNECT` before `QApplication` so they exit immediately on
  Wayland disconnect rather than reconnecting in-place. `forest` does the same
  during `QApplication` construction and restores the variable afterward so
  `forest-session` cleanly respawns the shell while user apps launched from
  Forest still reconnect automatically.
- `LockSupervisor` preserves `PR_SET_PDEATHSIG` (`SIGKILL`) on
  `forest-lockscreen` with a parent-PID check after `fork()`, and `Locker`
  avoids clearing logind's `LockedHint` while restoring a crash-surviving lock.
- `CrashRecovery` in `services-app` gates on `forest-locker.locked`, logind
  `LockedHint`, and `org.freedesktop.ScreenSaver` before atomically claiming
  `$XDG_RUNTIME_DIR/biome-crash-incident` via `renameat()` (ignoring markers
  for other `WAYLAND_DISPLAY`s) and showing a notification linking to session
  logs and `forest-report`.

## Live cursor reload & activation environment marker

When `forest-session` exports the session environment (no conflicting host/VT
graphical session detected), it writes an atomic `0600` per-display marker
`$XDG_RUNTIME_DIR/forest-session-env.<WAYLAND_DISPLAY>` containing its PID
(removed on shutdown, and by `startforest-wayland`'s fallback if `forest-session`
is killed).

- `Appearance → Cursor` writes `~/.icons/default/index.theme` atomically via
  `QSaveFile` (watched live by Biome), syncs GTK via `toolkitsync::applyCursorTheme()`,
  updates `forest`'s launcher environment via `org.forest.reloadCursorEnvironment`,
  and pushes `XCURSOR_THEME`/`XCURSOR_SIZE` to D-Bus `UpdateActivationEnvironment`
  and systemd `SetEnvironment` only when the current `WAYLAND_DISPLAY`'s marker
  exists and its PID is alive — so nested sessions never clobber the host.
- `forest` (`setup()` + `reloadCursorEnvironment()`), `XdgActivation::launch()`,
  `hotkeyconfig::executeCommand()`, `SupervisedProcess::start()`, and
  `LockSupervisor::spawn()` all pick up the saved cursor env for child processes.
- `cursorthemesettings` parses the selected theme's Xcursor binary TOC header
  (`xcursorparse`) and snaps/steps the size picker only through nominal sizes the
  theme ships.

## Recovering from a stuck lock

From another VT, `pkill -KILL forest-lockscreen`: forest-locker respawns
one, which takes over Biome's abandoned lock. Biome only accepts a new lock
client once the old one is gone, so `swaylock` alone fails while a hung
`forest-lockscreen` is still alive; to use it, `pkill -STOP forest-locker`
and kill the lockscreen first.

## Display settings

Three parts, all on `wlr-output-management-unstable-v1` plus Forest's own
D-Bus, so they work on any wlroots compositor (checked on Biome and sway):

- **`library/outputs`**: hand-bound protocol client (`OutputManager`;
  libkscreen has no wlroots backend), the profile model (`DisplayProfiles`)
  and layout fixups (`layoutedit`).
- **`displays` service in `services-app`** (`org.forest`
  `/org/forest/displays`, interface `org.forest.displays`). It is the only
  writer of `~/.config/Forest/Displays.conf`. It auto-picks a profile at
  login and on hotplug, applies layouts and profiles, draws the
  keep-or-revert and identify cards, and writes `display/primary_screen`
  (emitting `primaryChanged`, which `ScreenTracker::primary_changed`
  forwards).
- **System settings → Displays**: an editor. It reads heads directly and
  `test`s edits, but every apply and save goes through the service.

Behaviour worth knowing:

- **Matching.** An output's identity key is `make|model|serial` when the
  serial is non-empty and unique among connected heads, else the connector.
  A profile matches when its key set equals the connected set; the most
  recently used match wins. Auto-pick runs at login and when the connected
  set settles (3 s debounce) on a different set than at the last auto-pick.
  A monitor that drops off and returns within that window (some DP monitors
  do on power-off) is ignored, because Biome restores its settings itself. Identical monitors without serials are keyed by
  connector, so swapping their cables swaps their settings.
- **Apply and Save are separate.** Applying never writes a profile. The
  active profile is whichever saved one equals the live layout (and
  primary), if any.
- **Confirm/revert** covers changes to enabled, mode, scale or transform,
  not position or primary. The revert target is kept in `Displays.conf`
  (`pending_revert`) until Keep/Revert, so a service restart mid-confirm
  still reverts. Biome has already persisted the unconfirmed layout by then.
  A hotplug mid-confirm switches to a matching profile, or else reverts onto
  the heads that are still connected.
- **Biome persists every successful protocol apply** (from any client) to
  `[Outputs]` in `~/.config/Biome/Biome.conf` and restores it at startup.
  Forest's only writes to that file are `[Theme] name` and `accent` (theme page)
  and `[Keybindings]` (Hotkeys page).
- **Profile hotkeys** are ordinary `[hotkeys]` entries with
  `DBUS:…,method=applyProfile,arg=<profile id>` (or `nextProfile`),
  parsed/formatted by `library/hotkeyconfig`. Renaming a profile updates
  default descriptions, and deleting one removes its hotkeys.

Testing without extra monitors: headless Biome (fake heads, one custom mode
each). Override `XDG_CONFIG_HOME`, or its applies overwrite the real
`Biome.conf`:

```sh
XDG_CONFIG_HOME=/tmp/biome-cfg WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=2 \
  WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 biome -s <client>
```

Headless sway takes the same `WLR_*` variables, and `swaymsg create_output`
hotplugs another head. Plugin paths are baked in at build time (`FOREST_LIB_DIR`, `/usr/lib64/forest` on Fedora), so
to test a fresh `libservices-app.so` without staging it, load it from a
throwaway `QPluginLoader` program (register `org.forest` first, disable
quit-on-last-window-closed) under `dbus-run-session`, and drive it with
`gdbus call` and `wlr-randr`.

## Main menu search

- **Ranking:** results sort by match tier (`searchmatch::Tier`, best first),
  then kind (apps, settings pages, windows), then launch frecency, then name. A
  better text match always beats a more used app. Everything searchable is
  folded once when apps reload; only window titles are folded per keystroke.
- **Frecency (`AppUsage`)** is keyed by desktop ID with a two-week half-life.
  Because every score decays at the same rate, `log2(score) + last / halfLife`
  is computed once per launch and sorts correctly at any later time. The menu
  factory owns the one instance, shared by every menu.
- **Settings pages** are found through their plugins' JSON metadata, so the
  panel never loads a settings plugin. Each applet on the panel has its own
  page there, as in Forest Settings (`panelpages.h`).
- **Focus** stays in the search box. The highlighted row is plain state in
  `MenuList`, and keys go to the input method while it is composing.

## Greeter structure

`greeter/greeter-app`: a `QStackedWidget` in one card with `userselectview.*`
(`UserTile` list + "Other user..."), `passwordview.*` (known-user or manual
entry) and `sessionselectview`.

- Manual entry submits username and password together via greetd
  (`m_autoSubmitPending`, `m_pendingPassword`).
- Last user is stored in `QSettings("Forest","Forest")` `greeter/last_user`,
  written before `quit()` on `sessionStarted`.
- uid < 1000 (root) is filtered in `userlistmodel.cpp`; "Other user" covers it.
- `UserTile` lives in `userselectview.cpp` and needs `#include "userselectview.moc"`.
- QSS ids are `#login_*` (`login.css`, shared with the lockscreen).

## Debugging Wayland/Qt protocol issues (window roles, popups, layer-shell)

Static reasoning about Qt/QtWaylandClient/LayerShellQt internals is
unreliable for this class of bug — their source has moved around a lot
between Qt5/Qt6 and between installed-package versions vs. whatever branch
a GitHub search happens to land on. Wire-tracing the actual protocol
traffic settles it far more reliably:

1. Launch Biome nested inside the running Biome session as a fast,
   disposable, ground-truth compositor (see `biome/docs/history.md`'s "Phase
   0 — dev loop" — wlroots auto-detects the nested Wayland backend from the
   parent's `WAYLAND_DISPLAY`):
   ```sh
   WLR_BACKENDS=wayland /path/to/biome/build/core/biome
   ```
   (prints the `WAYLAND_DISPLAY` it picked, e.g. `wayland-1` — not the
   parent's socket).
2. Write a minimal throwaway Qt6 widgets program reproducing the exact
   shape under test (window flags, transient-parent calls, timing of
   `useLayerShell()` relative to `QApplication`, a fake non-toplevel
   "panel" frame if that's what's being tested) — link `Qt6::Widgets` and
   `LayerShellQt::Interface`.
3. Run it against the nested instance with protocol tracing on:
   ```sh
   env -u DISPLAY WAYLAND_DISPLAY=wayland-1 QT_QPA_PLATFORM=wayland \
     WAYLAND_DEBUG=1 ./throwaway-binary
   ```
4. Grep the trace for `get_toplevel` vs `get_popup` vs `get_layer_surface` /
   `set_anchor` / `set_size` — this settles "did it become a
   toplevel/popup/layer-surface" and "what size/anchors did it actually
   negotiate". Always check the installed `rpm -q` version of whatever Qt
   library is in question and fetch the matching source tag, not
   `dev`/`master`, when cross-referencing behavior against source.

No real mouse/keyboard interaction is needed for reproducing a
hotkey/D-Bus-triggered code path — a `QTimer::singleShot` calling `show()`
directly reproduces it fine.
