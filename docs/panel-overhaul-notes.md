# Panel Overhaul Design Notes (0.16.0)

Supplemental technical notes for Forest 0.16.0's `app-index`, combined
taskbar/quicklaunch, multi-edge panels, and panel tooltips in
[`docs/roadmap.md`](roadmap.md) (building on
[`docs/review-2026-11.md`](review-2026-11.md)). All patterns target pure Qt 6
Widgets + QSS and standard Wayland protocols.

## App index

`AppIndex` (`library/appindex`) is built: one entry per desktop file ID, kept
current by watching, plus `app_id` matching. The instance is **owned by the
panel host** and passed to applets through `PanelAppletContext`, like
`ToplevelTracker`: libraries are linked statically into each plugin module, so
a singleton would give each applet its own catalog and watchers.

Remaining, as a separate PR, is the main menu search rewrite:

- **Precomputed, accent-forgiving 10-tier search:**
  - Normalize once at load: NFD accent-stripping with ASCII fast path,
    camelCase + punctuation word splitting, word initials (`vsc` → Visual
    Studio Code), and `GenericName`/`Keywords`/`Comment` word lists.
  - Rank cheapest checks first: (1) exact name → (2) name prefix → (3) name
    word prefix → (4) initials (len ≥ 2) → (5) command prefix → (6)
    name/command substring (len ≥ 3) → (7) `GenericName`/`Keywords` word
    prefix → (8) 1-edit bounded Damerau–Levenshtein on name word prefixes
    (len ≥ 4, zero matrix allocation) → (9) bounded word-start subsequence
    (len ≥ 3, max gap 3) → (10) `Comment` word prefix.
- **O(1) keystroke frecency:** Key by desktop ID (not localized `Name`) with a
  14-day half-life (`score * 2^(-(now - last) / halfLife)`). Precompute
  `log2(score) + last / halfLife` on usage change so keystroke sorting is
  order-invariant without decay math per key; sort by
  `(tier ASC, frecency DESC, name ASC)`. Batch writes via a 10 s timer +
  `QSaveFile` in `$XDG_STATE_HOME/forest/app-usage`, pruning uninstalled IDs.
- **Same-name disambiguation:** For folded-name collisions (e.g. native +
  Flatpak Firefox), compute the first distinguishing label once on reload:
  `GenericName` → origin (`Flatpak` / `Snap` / `AppImage` / `Web app`) →
  command name → desktop ID.
- **View & IME hygiene:** Replace per-keystroke widget teardown in `mainmenu`
  with `QListView` + `QAbstractListModel` + `QStyledItemDelegate` (fully
  QSS-stylable via `QListView::item`) and minimal range diffs (resetting past
  ~32 steps). Keep real keyboard focus permanently in the search `QLineEdit`
  with a virtual selection index, ignoring navigation keys while
  `inputMethodComposing` is true so dead keys and CJK IME work smoothly.
- **Multi-source results:** Merge apps with a bounded recursive-descent
  calculator, open windows (from `ToplevelTracker`), and `forest-settings`
  pages (already carrying IDs, titles, and keywords in `settingsmanager.cpp`).

## Combined taskbar

A new `taskbar` applet combining pinned launchers with open windows. It is
built alongside `windowlist` and replaces it only once proven (see
[Rollout](#rollout)). `quicklaunch` stays as its own applet, for panels that
want launchers without a taskbar.

### Layouts

- **Labelled windows (default).** One icon + title button per window. A pinned
  app's icon-only button becomes the button of its first window; further
  windows of that app sit next to it.
- **Grouped icons (setting).** One fixed-width icon button per app. With
  several windows, a click opens the preview strip.
- Vertical panels always use grouped icons.
- **Order:** pins first, then unpinned apps in the order they opened. Dragging
  reorders within the pinned or unpinned section; it never pins or unpins.
- **Too many windows:** labelled buttons shrink down to icon-only. An overflow
  menu can come later.

### Behaviour

- **Left click:** launches a pin with no window here, otherwise activates the
  window. Clicking the focused window doesn't minimize it (same as
  `windowlist`).
- **Middle click:** always launches a new instance.
- **Windows on other workspaces (setting):**
  - *Ignore* (default): never shown, like `windowlist`. A pin whose windows are
    all elsewhere looks not running, and clicking it launches the app like
    `quicklaunch`. Single-instance apps may still raise their existing window
    through xdg-activation.
  - *Show on pinned apps*: the pin gets the `elsewhere` state, and clicking it
    switches to the app's most recently used window. Unpinned apps open only
    elsewhere stay hidden.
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
and exposes state; it never paints indicators or picks colours, sizes or
margins itself.

- **Real child widgets, not `paintEvent` drawing:** `#taskbarButton` contains
  `#taskbarIcon`, `#taskbarTitle`, `#taskbarIndicator`, `#taskbarBadge` and
  `#taskbarProgress`, each a plain widget with the full QSS box model. The
  preview strip and its items are named the same way.
- **State as dynamic properties on `#taskbarButton`:** `layout`
  (`labelled`/`grouped`), `pinned`, `running`, `active`, `minimized`,
  `elsewhere`, `urgent`, `windows` (`0`/`1`/`many`) and `edge` (panel edge).
  Always set them, even where the base theme ignores them, so themes can use
  any of them.
- **Placement QSS can't express** (which side the indicator sits on, badge
  corner, icon size) goes through `Q_PROPERTY`s settable with `qproperty-*`.
- **Gotchas:** property selectors only match at polish time, so repolish the
  button *and its children* when a property changes, and only when it actually
  changed. Qt doesn't match pseudo-states on ancestors
  (`#taskbarButton:hover #taskbarIndicator`), so expose hover/pressed as
  properties too.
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

### Later stages

- **Preview strip** for grouped icons: live previews of each window with a
  close button. Clicking pins it open (arrows / Enter / Delete / Esc); a click
  while it is open from hover must not close it. Falls back to a title list
  when previews are off.
- **`com.canonical.Unity.LauncherEntry` badges and progress:** own
  `com.canonical.Unity` and track `Update(s, a{sv})` per
  `(desktopId, sender)`, cleaned up with `QDBusServiceWatcher`. Provides count
  (`1..99`, `99+`), progress and `urgent`. Counts belong to the app, so they
  show on a pin wherever its windows are.
- **Drag-hover raise:** 600 ms over a button during a file drag activates the
  window; non-`.desktop` drops are ignored so the drag continues.
- **Recent files** in the context menu, from
  `$XDG_DATA_HOME/recently-used.xbel`.

### Rollout

1. `taskbar` with the labelled layout, `windowlist`'s hover preview, the
   other-workspaces setting and all QSS states, added by hand in panel settings. `windowlist` stays the default.
2. Grouped icons layout and preview strip.
3. Badges and progress.
4. Drag-hover raise and recent files.
5. **Switch-over, once tested in daily use** (needs stage 1 only): the
   default `Panel.conf` uses `taskbar` with the default launchers pinned in it
   and no `quicklaunch`; a settings upgrade replaces `windowlist` with
   `taskbar` in place and carries its preview/width settings over, leaving any
   `quicklaunch` and its launchers alone; then delete `windowlist`.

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
  taskbar indicators on the screen-edge side and badges away from it; stack
  vertical clock time, AM/PM, and compact date (`dd/MM`) on separate lines.
- **Shared `PanelTooltip` (`panel-library`):** Replace bare
  `QWidget::setToolTip()` calls across applets with a single QSS-styled
  tooltip anchored via `panelAnchor(hoveredWidget, CenteredOnWidget)`
  (`Qt::ToolTip | Qt::WindowDoesNotAcceptFocus`,
  `Qt::WA_TransparentForMouseEvents`): ~450 ms initial hover delay, instant
  retargeting across adjacent panel items, and instant hide on pointer leave
  or button press.
