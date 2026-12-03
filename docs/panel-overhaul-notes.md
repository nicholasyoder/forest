# Panel Overhaul Design Notes (0.16.0)

Supplemental technical notes for Forest 0.16.0's `app-index`, combined
taskbar/quicklaunch, multi-edge panels, and panel tooltips in
[`docs/roadmap.md`](roadmap.md) (building on
[`docs/review-2026-11.md`](review-2026-11.md)). All patterns target pure Qt 6
Widgets + QSS and standard Wayland protocols.

## App index

Place the index in a shared library (e.g. `library/appindex` or
`panel-library`) so `mainmenu`, the combined taskbar, and future audio-app
matching share one in-memory catalog with zero per-window disk scans.

- **Spec-compliant desktop-ID precedence:** Compute
  `id = QDir(dir).relativeFilePath(path).replace('/', '-')` across
  `QStandardPaths::standardLocations(ApplicationsLocation)` in priority order.
  Insert `id` into `seen` **before** evaluating `Hidden`, `NoDisplay`,
  `TryExec`, or `OnlyShowIn` so a user's local `Hidden=true` override actually
  hides the system `.desktop` entry.
- **Robust watching:** Debounce reloads with a 250 ms single-shot `QTimer`;
  watch the nearest existing ancestor for XDG dirs that do not exist yet (e.g.
  user Flatpak exports); watch subdirectories recursively and individual
  `.desktop` files (in-place edits don't fire `directoryChanged`); track
  canonical symlink targets for ostree/Flatpak atomic swaps with a 10 s retry
  timer if `QFileSystemWatcher::addPaths()` rejects any paths.
- **Precomputed, accent-forgiving 10-tier search:**
  - Normalize once at load: NFD accent-stripping with ASCII fast path,
    camelCase + punctuation word splitting, word initials (`vsc` → Visual
    Studio Code), and `GenericName`/`Keywords`/`Comment` word lists.
  - Unwrap `Exec=` to a clean command name: skip `env` options/assignments,
    `sh`/`bash` `-c`, `flatpak run [--command=]` (falling back to the last
    dotted app-ID segment), `snap run` / `/snap/bin/`, and strip `.AppImage`
    arch/version suffixes.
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

- **4-stage `findDesktopId(appId)` cascade:** Strip any trailing `.desktop`
  from `app_id`, then match: (1) exact `baseId` (case-insensitive) → (2)
  `StartupWMClass` (case-insensitive) → (3) last reverse-DNS segment
  (`org.kde.kate` ↔ `kate`) → (4) `Exec=` program basename. Within each tier,
  prefer visible (`!NoDisplay`) entries over hidden helper `.desktop` files.
- **Source model + per-panel filtered proxy:** One shared source model holds
  pinned desktop IDs and all open windows grouped by app key (`desktopId` or
  `"app:" + appId`); each panel instance wraps it in a proxy filtered by
  `(panelOutput, workspaceFilter, attentionOverride)`. Running indicator,
  count, previews, click action, and "Close all" operate on that panel's
  filtered window list.
- **Click, deduplication & safe drag-to-pin:**
  - Clicking a pinned app whose windows are open on another workspace/output
    activates its MRU window rather than spawning a duplicate instance;
    middle-click always launches a new instance.
  - Merge a running Flatpak/native window into a pinned non-imported entry
    when their `Name` matches exactly.
  - When a user drags a custom `.desktop` file onto the taskbar that differs
    from installed entries, copy it to app data under a SHA-256
    content-addressed filename (`0600`) so later edits or deletions of the
    source file cannot hijack or break the pin.
- **Standard `zwlr_foreign_toplevel_handle_v1` additions (`library/toplevels`):**
  - Track `parent` → suppress child dialogs from getting separate taskbar
    buttons and propagate child attention up the parent chain (cycle-bounded).
  - Track `output_enter` / `output_leave` → enables per-monitor taskbar
    filtering over 100% standard Wayland protocols.
  - Expose `setRectangle(QWindow *panelSurface, QRect)` → enables compositor
    minimize-to-button animations.
- **`com.canonical.Unity.LauncherEntry` badges & progress:** Claim
  `com.canonical.Unity` and listen for `Update(s, a{sv})` per
  `(desktopId, senderUniqueName)` with `QDBusServiceWatcher` crash cleanup to
  render numeric counts (`1..99`, `99+`), progress bars (`0.0..1.0`), and
  `urgent` highlights for Firefox, Telegram, Thunderbird, Steam, and Discord.
- **Interaction polish:**
  - Drag-hover spring-loading: 600 ms hover over a taskbar button during a
    file drag raises the window (ignoring non-`.desktop` drops so the drag
    continues).
  - Multi-window click opens the preview strip in pinned/click mode (arrow /
    Enter / Delete / Esc navigation), with cycling retained as an option.
  - Jump lists: `[Desktop Action ...]` plus `$XDG_DATA_HOME/recently-used.xbel`
    entries in the taskbar button's right-click `QMenu`.

## Multi-edge panels and tooltips

- **Per-panel edge context:** Store each panel's `Qt::Edge`
  (`Top`/`Bottom`/`Left`/`Right`), output, and orientation on the panel
  toplevel window instead of reading a single global `Panel.conf` `position`
  key. `panelAnchor(launcher, policy)` derives anchor/gravity directly from
  `launcher->window()`, supporting simultaneous panels on any edge.
- **Vertical panels:** Enforce a minimum thickness floor (~56 px) so clocks
  and indicators remain legible; flip `GeometryManager` to
  `AnchorTop | AnchorBottom | AnchorLeft/Right`, `setFixedWidth(thickness)`,
  and a vertical 1 px auto-hide input-region mask; place active/progress
  dashes on the screen-edge side and count badges away from the edge; stack
  vertical clock time, AM/PM, and compact date (`dd/MM`) on separate lines.
- **Shared `PanelTooltip` (`panel-library`):** Replace bare
  `QWidget::setToolTip()` calls across applets with a single QSS-styled
  tooltip anchored via `panelAnchor(hoveredWidget, CenteredOnWidget)`
  (`Qt::ToolTip | Qt::WindowDoesNotAcceptFocus`,
  `Qt::WA_TransparentForMouseEvents`): ~450 ms initial hover delay, instant
  retargeting across adjacent panel items, and instant hide on pointer leave
  or button press.
