# Multiple Panels and Applet Instances (0.16.0)

Design for per-instance applet settings and several panels, tracked in
[`roadmap.md`](roadmap.md). Decided 2026-12-22; not implemented yet. Vertical
panels and tooltips are in
[`panel-overhaul-notes.md`](panel-overhaul-notes.md#multi-edge-panels-and-tooltips).

**Goals:** two Quicklaunch applets with different launchers, two Sensors applets
with different sensors, and panels with their own edge, autohide and applets.

**Starting point:** `Panel.conf` already gives each applet an `id`, and it reaches
the applet as `PanelAppletContext::instanceId`, but no applet uses it: settings
are one file or group per applet *type*. `panel` is plugin, D-Bus object and
window in one, with one flat set of settings.

## Out of scope

- **Other screens:** every panel stays on the primary screen (roadmap, Later).
- **Several instances of the complicated applets:** they become single-instance,
  so battery alerts, taskbar pins and the volume/clipboard services' settings
  don't change.
- **Quicklaunch settings page** (roadmap, Later).

## Single- and multi-instance applets

`"multiple": true` in the applet's JSON metadata opts in; the default is one
instance across *all* panels.

| Multiple | Single |
|---|---|
| `clock`, `sensors`, `cpumonitor`, `memorymonitor`, `gpumonitor`, `vrammonitor`, `quicklaunch`, `deskswitch`, separators | `mainmenu`, `taskbar`, `windowlist`, `volume`, `clipboard`, `devices`, `batterymonitor`, `systray` |

- Single applets keep their current settings files and keys.
- The Add menu greys out a single applet that's already on any panel. It can
  still be moved to another panel.
- The host also enforces it: it skips later duplicates of a single applet with a
  warning, in case the config was edited by hand.

## Storage

`Panel.conf` has the layout, with one group per panel. Groups are keyed by ID
rather than array index, so removing a panel doesn't renumber the others.

```ini
[General]
panels=panel-1, panel-2

[panel-1]
position=Top
autohide=false
autohide_delay=1000
applets\1\name=quicklaunch
applets\1\id=quicklaunch-1
applets\size=1
```

Each instance of a multi-instance applet with settings has
`~/.config/Forest/panel/<id>.conf`, with flat keys as in today's per-type files.
`QSettings("Forest", "panel/" + id)` works and creates the directory. Separate
files keep applet code nearly unchanged, and a damaged one only affects its applet.

- **IDs** are unique across all panels, never change, and never show in the UI.
  `makeInstanceId()` must check every panel *and* skip IDs that still have a
  file, so a new applet can't inherit old settings.
- **Moving** an applet to another panel keeps its ID and settings.
- **Removing** one deletes its file; confirm first if it has saved settings.
  Order: write `Panel.conf`, call reload, and delete once the call returns or
  fails, so a live applet can't write the file back.
- Never delete files just because `Panel.conf` doesn't mention them: a damaged
  `Panel.conf` would then wipe every applet's settings.

`panelconfig.h` gets the new codec and a helper that opens an instance's settings.

## Applet changes

- **Clock, graph monitors, sensors, quicklaunch:** open the instance's file.
  `GraphMonitor` takes the instance ID instead of `settingsApp`, and
  `gpumonitorsettings.cpp` / `vrammonitorsettings.cpp` also read the saved device
  directly from the per-type file.
- **Sensors:** the sensor selection also filters the popup, so rename
  `hiddenbars` to `hiddensensors` and show the list in both display modes.
- **Quicklaunch:**
  - Drop `notifyLaunchersChanged()`, the `addlauncher` D-Bus method, its
    `forestbus` endpoint and the main menu's "Add to quicklaunch". Dragging from
    the main menu already works.
  - Show a placeholder while empty: it has zero width otherwise, so a new
    instance would be invisible with nowhere to drop.
- **Main menu:** `hasTaskbar()` and `availableSettingsPages()` must look at every
  panel.

## Settings app

```
Desktop & Panel
  Panel 1
    Clock 1
    Clock 2
    Volume
  Panel 2
    Sensors
```

- **Names:** numbered by position on the panel, and only if the panel has several
  of that applet. Panels are numbered by their order in `panels`; a lone one is
  just "Panel".
- **Paths:** `desktop/<panel-id>` and `desktop/<panel-id>/<applet-id>`. The panel's
  context menu and the gear buttons link to the exact page. Applets without
  settings get no page.
- **Page creation:** applet settings modules stop returning a page with a fixed
  path. They create one page per instance on request (new interface, so bump the
  IID), and their JSON names the applet instead of a path.
- **Live tree:** `SettingsManager` builds the tree once today. It needs to add,
  remove, rename and reorder pages as panels and applets change. This replaces
  `set_child_visible()`.
- **Search:** a shared helper turns `Panel.conf` + metadata into the list of pages,
  used by both `SettingsManager` and the main menu, which must still not load
  plugins. Results name the panel ("Clock 2 – Panel 1").
- **`SettingsBinder::for_applet()`** takes the instance and reloads by applet ID
  (`reloadapplet(id)`) instead of settings path.

Gotchas:

- Binders and connections are parented to the plugin today. They must belong to
  the page, or they outlive it and keep writing.
- Before a page is destroyed, flush pending edits if the applet moved, and drop
  them if it was removed.
- "Remove this panel" runs from the page it removes, so delete that page later.
- `tests/checks/check_dbus_applets.py` assumes fixed page paths.

### Panel page

Position, autohide, hide delay and applet list as today, plus "Move to" another
panel for applets, "Add panel" and "Remove this panel".

- **One panel per edge.** Every edge stays selectable. Choosing an occupied one
  swaps the two panels, and the option says so: "Top (swaps with Panel 2)". Save
  both positions in one write followed by one reload. Only `position` is swapped;
  autohide and applets stay with their panel.
- **Add panel** creates an empty one on the first free edge, and is disabled when
  none is free. Only Top and Bottom exist until vertical panels land, so that's two.
- **Remove this panel** asks first, since it also removes its applets and their
  settings. The last panel can't be removed.
- If a hand-edited config has two panels on one edge, the host moves the later one
  to a free edge, or skips it if there is none, with a warning.

## Panel process

- Split `panel` into **`PanelHost`** (plugin, D-Bus object, shared
  `ToplevelTracker` and `AppIndex`) and one **`Panel`** per group (window,
  geometry, autohide, applets, context menu). `AutoHideManager` and `panelanchor`
  already work per window.
- **`reload()`** replaces `reloadsettings()` and `reloadplugins()`. It compares by
  ID and only creates, removes, reorders or updates what changed, so other applets
  keep their state. An applet that changed panels is recreated.
- Biome gives corners to the panel created first, so the order in `panels` decides
  once vertical panels exist.

## Settings upgrade

Part of `upgrade_0_16_0()`, with tests in `tests/settings_upgrade_test.cpp`. No
backward compatibility beyond this.

1. The flat `position`/`autohide`/`autohide_delay` keys and `plugins` array become
   `[panel-1]`. Keep only the first of a duplicated single applet.
2. Copy each multi-instance applet's old file to every instance of it, then delete
   it: `Clock`, `CPU Monitor`, `Memory Monitor`, `GPU Monitor`, `VRAM Monitor`,
   `Temperature Monitor`, `Quicklaunch`. Leave files of applets that aren't on the
   panel.

- Only run while the old `plugins` array exists, so repeating it is harmless.
- The earlier 0.16.0 steps use `panelconfig::readPlugins()`/`writePlugins()`. Keep
  that old format in the upgrade code when `panelconfig.h` changes.
- Dev configs already say `version=0.16.0`: set `version=0.15.0` in `Forest.conf`
  once to run it.
- The `windowlist` to `taskbar` switch-over must run after this, on the new format.

Also update:

- `etc/forest/`: new-format `Panel.conf`, and `panel/quicklaunch-1.conf` instead of
  `Quicklaunch.conf`. `load_defaults()` only copies top-level files today.
- Packaging (`packaging/forest.spec`, `debian/forest.install`) and `forest-report`'s
  config allowlist.
- `AGENTS.md`'s panel plugin, settings page and D-Bus sections.

## Order of work

One PR each, with its changelog entry:

1. **Per-instance settings**, still with one panel: `multiple`, new `Panel.conf`
   format and instance files, applet changes, per-instance settings pages, upgrade.
2. **Multiple panels:** `PanelHost`/`Panel` split, `reload()`, Panel page additions.
3. **Vertical panels and tooltips.**

Delete this doc when done, moving anything durable to `AGENTS.md`.
