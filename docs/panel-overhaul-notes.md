# Panel Overhaul Design Notes (0.16.0)

Supplemental technical notes for Forest 0.16.0's combined taskbar, multi-edge
panels, and panel tooltips in [`docs/roadmap.md`](roadmap.md) (building on
[`docs/review-2026-11.md`](review-2026-11.md)). All patterns target pure Qt 6
Widgets + QSS and standard Wayland protocols.

## Combined taskbar

A new `taskbar` applet combining pinned launchers with open windows. It is
built alongside `windowlist` and replaces it only once proven (see
[Rollout](#rollout)). `quicklaunch` stays as its own applet, for panels that
want launchers without a taskbar.

### Layouts

- **Labelled windows (default).** One icon + title button per window.
- **Grouped icons (setting).** One square icon button per app, longer by the
  cards behind it when it has several windows.
- Vertical panels always use grouped icons.
- **Pinned apps (setting, either layout):**
  - *Open in place*: the pin becomes the app's button (or its first window's,
    with further windows next to it) where it is.
  - *Move after the pins*: an open app's button moves to the open apps after
    the remaining pins, and back when its last window closes.
  - *Keep separate from windows* (default, closest to `quicklaunch` +
    `windowlist`): pins are plain launchers, like `quicklaunch`,
    and always launch. Labelled windows follow in the order they opened, not
    grouped by app, like `windowlist`; grouped icons still get one per app.
    Optionally with the panel's own separator (`PanelSeparator`) in between.
- **Order:** pins first, then the other open apps in the order they opened.
  Dragging reorders within either section; it never pins or unpins.
- **Too many windows:** labelled buttons shrink down to icon-only. An overflow
  menu can come later.

### Behaviour

- **Left click:** launches a pin with no window here, otherwise activates the
  window, or the first one of a grouped icon. Clicking the focused window
  doesn't minimize it (same as `windowlist`).
- **Middle click:** always launches a new instance.
- **Windows on other workspaces (setting):**
  - *Ignore* (default): never shown, like `windowlist`. A pin whose windows are
    all elsewhere looks not running, and clicking it launches the app like
    `quicklaunch`. Single-instance apps may still raise their existing window
    through xdg-activation.
  - *Show on pinned apps*: the pin gets the `elsewhere` state, and clicking it
    switches to the app's most recently used window. Unpinned apps open only
    elsewhere stay hidden. No effect on separate pins.
  - *Always show*: like any other window.
- **Pinning:** "Pin to Taskbar" / "Unpin from Taskbar" in the button's menu,
  "Pin to taskbar" in the main menu, or dropping a `.desktop` file.
- **Context menu:** `[Desktop Action ...]` entries, then the window actions
  `windowlist` has today, pin/unpin and close (all of the app's windows here,
  when grouped).
- **Dialogs:** a window whose `parent` has a button gets none of its own.
- **Unmatched windows:** normal button with the fallback icon, no pin entry
  (there is no launch command to pin).

### Styling

Every visual state must be themeable from QSS. C++ builds the widget structure
and exposes state; it never paints state or picks colours, sizes or
margins itself.

- **Real child widgets, not `paintEvent` drawing:** `#taskbarButton` contains
  `#taskbarFace` (the button's card, with the border and fill that show its
  state), `#taskbarStack` (one or two cards behind it for several windows,
  with an opaque `#taskbarBack` between them and the face),
  `#taskbarIcon`, `#taskbarTitle`, `#taskbarBadge` and `#taskbarProgress`, each
  a plain widget with the full QSS box model. The preview strip and its items
  are named the same way.
- **State as dynamic properties on `#taskbarButton`:** `layout`
  (`labelled`/`grouped`), `pinned`, `running`, `active`, `minimized`,
  `elsewhere`, `urgent`, `windows` (`0`/`1`/`many`), `gap` (`false` for pins
  that are only launchers, unless a window is next) and `edge` (panel edge).
  Always set them, even where the base theme ignores them, so themes can use
  any of them.
- **Placement QSS can't express** (which side the progress bar is on, badge
  corner, icon size, how far the cards behind stick out) goes through
  `Q_PROPERTY`s settable with `qproperty-*`.
- **Gotchas:** property selectors only match at polish time, so repolish the
  button *and its children* when a property changes, and only when it actually
  changed. Qt doesn't match pseudo-states on ancestors
  (`#taskbarButton:hover #taskbarFace`), so expose hover/pressed as
  properties too.
- Hover and pressed share `#panelButton`'s rules in `shared.css`. Open windows
  get a border when grouped, but not when labelled: the label shows it. The
  focused one gets an accent border when grouped, and the pressed look when
  labelled, like `windowlist`.
- Defaults go in `base/forest.css`, with variants overriding as usual.

### Model

- One shared model on the applet factory holds pins and open windows keyed by
  app (`desktopId` or `"app:" + appId`). Each panel instance has its own
  filtered view (workspace, later output); running state, counts, previews and
  "Close" all use that filtered list. Plain `QObject`s are enough, since the
  buttons are widgets rather than an item view.
- Regroup a window when its `app_id` changes: LibreOffice's differs between
  the Start Center and each app.
- The protocol has no usage order, so track MRU from `activated` changes.
- **Matching windows to apps:** `AppIndex::findDesktopId()`. In order: desktop
  ID, then `StartupWMClass` (visible entries first, so a visible WM class match
  beats a `NoDisplay` ID), then last reverse-DNS segment, then command name.
  The last two only when a single app matches.
- **Pins** live in `Taskbar.conf`, shared by every taskbar instance: a desktop
  ID for installed apps, an absolute path for any other `.desktop` file.
- **`library/toplevels` additions:** `parent`, plus
  `output_enter`/`output_leave` for per-monitor filtering (with multiple
  panels). Biome already sends both.

### Previews, badges, drags and recent files

- **Preview strip** for grouped icons, opened by hovering: live previews of each
  window with a close button. Falls back to a title list when previews are off
  or don't fit. The images' drop shadow is set in C++, as QSS has none.
- **`com.canonical.Unity.LauncherEntry` badges and progress:** own
  `com.canonical.Unity` and track `Update(s, a{sv})` per
  `(desktopId, sender)`, cleaned up with `QDBusServiceWatcher`. Provides count
  (`1..99`, `99+`), progress and `urgent`. Counts belong to the app, so they
  show on a pin wherever its windows are, but on the first window's button if
  the app has one apart from its pin.
- **Drag-hover raise:** 600 ms over a button during a file drag activates the
  window; non-`.desktop` drops are ignored so the drag continues.
- **Recent files** in the context menu, from
  `$XDG_DATA_HOME/recently-used.xbel`.

### Rollout

`taskbar` is built and added by hand in Panel Settings; `windowlist` is still
the default. **Switch-over, once tested in daily use:** the default `Panel.conf`
uses `taskbar` with the default launchers pinned in it and no `quicklaunch`; a
settings upgrade replaces `windowlist` with `taskbar` in place and carries its
preview/width settings over, leaving any `quicklaunch` and its launchers alone;
then delete `windowlist`.

### Not doing

- **Per-window urgency from the compositor:** wlr-foreign-toplevel v3 has no
  urgent state; waiting on a standard (see Biome's roadmap).
- **Minimize-to-button animation (`set_rectangle`):** Biome neither handles it
  nor animates minimize.
- **Merging native and Flatpak apps by name:** they stay separate, as in the
  app index.

## Multi-edge panels and tooltips

- **Per-panel edge context:** Store each panel's `Qt::Edge`
  (`Top`/`Bottom`/`Left`/`Right`), output, and orientation on the panel
  toplevel window instead of reading a single global `Panel.conf` `position`
  key. `panelAnchor(launcher, policy)` derives anchor/gravity directly from
  `launcher->window()`, supporting simultaneous panels on any edge.
- **Vertical panels:** Enforce a minimum thickness floor (~56 px) so clocks
  and indicators remain legible; flip `GeometryManager` to
  `AnchorTop | AnchorBottom | AnchorLeft/Right`, `setFixedWidth(thickness)`,
  and a vertical 1 px auto-hide input-region mask; by default the theme puts
  taskbar progress bars on the screen-edge side and badges away from it; stack
  vertical clock time, AM/PM, and compact date (`dd/MM`) on separate lines.
- **Shared `PanelTooltip` (`panel-library`):** Replace bare
  `QWidget::setToolTip()` calls across applets with a single QSS-styled
  tooltip anchored via `panelAnchor(hoveredWidget, CenteredOnWidget)`
  (`Qt::ToolTip | Qt::WindowDoesNotAcceptFocus`,
  `Qt::WA_TransparentForMouseEvents`): ~450 ms initial hover delay, instant
  retargeting across adjacent panel items, and instant hide on pointer leave
  or button press.
