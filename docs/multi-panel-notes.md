# Panel Layout (0.16.0)

What's left of the design for several panels, tracked in [`roadmap.md`](roadmap.md).
Decided 2026-12-22. Several panels, one per screen edge, each with its own settings
and applets, are done: see `AGENTS.md`'s panel plugin section. Vertical panels and
tooltips are in
[`panel-overhaul-notes.md`](panel-overhaul-notes.md#multi-edge-panels-and-tooltips).

## Out of scope

- **Other screens:** every panel stays on the primary screen (roadmap, Later).
- **Several instances of the complicated applets:** they are single-instance, so
  battery alerts, taskbar pins and the volume/clipboard services' settings stay simple.
- **Quicklaunch settings page** (roadmap, Later).

## Vertical panels

- Add Left and Right to `panelconfig::edges`, which the settings page, new panels and
  conflicting ones all use.
- Biome gives corners to the panel created first, so the order in `panels` decides.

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

1. **Length, alignment and stretchers.**
2. **Vertical panels and tooltips.**

Delete this doc when done, moving anything durable to `AGENTS.md`.
