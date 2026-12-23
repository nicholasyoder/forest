# Multiple Panels (0.16.0)

Design for several panels, tracked in [`roadmap.md`](roadmap.md). Decided
2026-12-22. Per-instance applet settings, the first step, are done: `Panel.conf`
has a group per panel, and the codec, settings tree and page list handle several,
but the panel process shows only the first and Forest Settings can't add more. See
`AGENTS.md`'s panel plugin section. Vertical panels and tooltips are in
[`panel-overhaul-notes.md`](panel-overhaul-notes.md#multi-edge-panels-and-tooltips).

**Goal:** panels with their own edge, autohide and applets.

## Out of scope

- **Other screens:** every panel stays on the primary screen (roadmap, Later).
- **Several instances of the complicated applets:** they are single-instance, so
  battery alerts, taskbar pins and the volume/clipboard services' settings stay simple.
- **Quicklaunch settings page** (roadmap, Later).

## Applets

- A single applet is limited to one across *all* panels. The Add menu already
  checks every panel, but the host only checks its own.
- **Moving** an applet to another panel keeps its ID and settings; its settings page
  follows with any pending edits.
- **Removing** a panel deletes its applets' files. Order: write `Panel.conf`, call
  reload, and delete once the call returns or fails, so a live applet can't write
  the file back. Never delete files just because `Panel.conf` doesn't mention them:
  a damaged one would then wipe every applet's settings.
- **Main menu:** `settingsPagesLoaded` relies on every applet change recreating the
  menu, which `reload()` stops doing.

## Settings app

"Remove this panel" runs from the page it removes, so delete that page later.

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

## Length, alignment and stretchers

- **Stretcher:** a built-in item like the separator, any number per panel, that
  takes the free space. Several share it equally, so one on each side of an applet
  roughly centers it. It is invisible, and right-clicking it opens the panel's menu.
- **Taskbar** no longer stretches: it is as long as its buttons. Its `sizeHint()`
  is zero along the panel today and needs to be real. An empty one keeps enough
  length to drop a pin on.
- **Shrinking:** an applet opts in with a `shrink` metadata key, replacing
  `stretch` (only the taskbar used it). When space runs out, the panel shrinks
  those applets from `sizeHint()` down to `minimumSizeHint()` and keeps the others
  at `sizeHint()`. Nothing in the panel is specific to the taskbar, so the systray
  can opt in once it has its overflow drawer.
- **Length** (per panel): *Full width* (default) or *Fit contents*; "Full height"
  on vertical panels. In *Fit contents*, stretchers take no space.
- **Alignment** (per panel): Left/Center/Right, or Top/Center/Bottom on vertical
  panels. Stored as `start`/`center`/`end`, so it survives changing edges. It
  places the applets in a full-width panel, or the whole panel on its edge when
  it fits its contents. Default `start`.
- **Upgrade:** add a stretcher right after the taskbar in existing panels and the
  default `Panel.conf`, so they look the same as before.

### Settings

Both go below Position on the Panel page, as combo boxes:

- **Length**, then **Alignment**, whose choices follow the panel's edge.
- Alignment does nothing in a full-width panel with a stretcher: disable it there,
  with the description "The stretcher fills the free space".
- Stretcher sits next to Separator at the end of the Add menu.

### Fitting contents

- Keep the layer surface spanning the whole edge, as now, and shrink only the
  visible `#panel` frame inside it. The rest is transparent, and an input mask
  covering just the frame lets clicks through, as autohide already does. The hover
  strip of a hidden panel is limited to the frame's extent too.
- A surface sized to its contents would need layer-shell v5's `set_exclusive_edge`
  to reserve space from a corner (Biome offers v4), a length cap of its own, and a
  resize round trip whenever a window opens.
- It still reserves its whole edge when it isn't autohidden, as layer-shell can't
  reserve part of one. Maximized windows leave a gap beside it.

## Order of work

One PR each, with its changelog entry:

1. **Multiple panels:** `PanelHost`/`Panel` split, `reload()`, Panel page additions.
2. **Length, alignment and stretchers.**
3. **Vertical panels and tooltips.**

Delete this doc when done, moving anything durable to `AGENTS.md`.
