# Panel Layout (0.16.0)

What's left of the design for several panels, tracked in [`roadmap.md`](roadmap.md).
Decided 2026-12-22. Several panels, one per screen edge, each with its own settings
and applets, and their length, alignment and stretchers are done: see `AGENTS.md`'s
panel plugin section. Vertical panels and tooltips are in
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
- **Length and alignment** only handle horizontal panels so far. `Panel` needs its
  layout direction, `PanelLayout`, `alignment` and `update_extent()` to follow the
  orientation; `GeometryManager`'s input region already does. The settings page needs
  "Full height" and Top/Center/Bottom, still stored as `start`/`center`/`end`.

Delete this doc when done, moving anything durable to `AGENTS.md`.
