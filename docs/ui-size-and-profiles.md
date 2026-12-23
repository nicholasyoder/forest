# UI Size and Desktop Profiles (design)

Pre-implementation notes for two related features:

- **UI size:** one size control, global and per panel, that scales a theme's
  icons, padding, corner radii and so on together.
- **Desktop profiles:** ready-made setups and the user's own saved ones, to switch
  between.

## UI size

### Approach

The theme's CSS as written is the baseline (100%). `foresttheme::stylesheet()`
gets a scale parameter and multiplies the lengths in the text before Qt parses
it. Themes need no changes to work.

- **Scaled:** `width`/`height` (and `min-`/`max-`), `padding`, `margin`,
  `border-radius`, `spacing`, `icon-size`, sub-control offsets (`left` etc.),
  `qproperty-iconSize`, `qproperty-stackOffset`. Unitless values too
  (`min-height: 30`).
- **Text:** `font-size` is scaled as well, by the text size, which normally equals
  the UI size (see Settings). Text without a `font-size` rule uses the application
  font, so the preprocessor also puts `* { font-size: … }` first in the sheet.
  Being the least specific rule, it loses to any `font-size` in the theme.
- **Not scaled:** border widths, anything of 1px or less (hairlines such as
  `#panelSeparator`), and the `9999px` "no maximum" idiom.
- **Exceptions, written in the theme** and resolved by the same preprocessor.
  Everything else is scaled automatically:
  - `fixed(50px)`: never scaled.
  - `scaled(2px)`: scaled although its property normally isn't, e.g. a thick border.
  - `max(a, b)`: the larger of the two after scaling.

Scaling is linear. Icons, padding and radii keep their proportions, so pill
shapes stay pills and a 3px radius becomes 4-5px at 150%. If a theme ever needs
a different curve, add a function rather than a second user setting.

### Per panel

Each `Panel` sets its own scaled `forest.css` + `shared.css` on `#panel` with
`setStyleSheet()`. The application stylesheet stays at the global size.

- A widget's stylesheet beats the application's whatever the specificity, so the
  panel's must be complete: `shared.css` has the hover and pressed rules that
  `#panelButton`'s base border would otherwise override.
- Popups, tooltips and the panel's context menu have no parent widget, so they
  don't inherit it and follow the global size. That is what we want: a big dock
  shouldn't have big menus. Don't parent them to the panel.
- Skip the panel stylesheet when its size and text size equal the global ones.
- `loadstylesheet` must also rebuild the panels' stylesheets.

Tried with the current Round and Circle layers (offscreen, 40 icon buttons): a
panel at 150% went from 36 to 53px (Round) and 48 to 72px (Circle), icons from
22 to 33px, and a second panel and popup were unaffected. Setting the stylesheet
took about 12 ms, fast enough for a live slider.

### Vertical panels

Scaling is the same for both orientations, and so is the baseline thickness: a
vertical panel with only a quicklaunch is as narrow as a horizontal one is high.
The 50px width the themes give vertical panels today goes away.

- **Contents can make a panel thicker.** An applet that doesn't fit, such as a clock
  on a vertical panel, widens it.
- An explicit QSS `min-width` replaces the layout's own minimum instead of adding to
  it, so `Panel` has to take the larger of the theme's thickness and what the
  applets need. The theme's `max-width`/`max-height` must not cut that off.
- The thickness must not change with every clock tick or graph value: applets
  should ask for the widest text they can show.
- **Polish wide applets later:** make them narrower where possible. If one can't
  work, let its metadata limit it to horizontal panels.

### Settings

- `Forest.conf` `ui_size`: percent, default 100. On the Appearance pages.
- `Panel.conf` `<panel-id>/size`: percent. Absent means "same as the UI size", which
  is the default for new panels; a size of its own is a customization. It replaces
  the global size rather than multiplying it, so the number shown is the size you
  get.
- **Text size:** `ui_text_size` and `<panel-id>/text_size`, in percent of the size set
  on the Fonts page. Absent means automatic: the same as the UI size, or as the
  panel's own size if it has one. A panel using the global size also uses the global
  text size unless it sets its own.
- Slider from 75 to 250%, applied live, with "Use global size" for panels. At 220%,
  22px icons are 48px.
- UI size only covers Forest's own UI and Biome's decorations. Everything else is
  what display scale and font size are for.

### Sizes set in C++

The stylesheet can't reach these, and they decide the order of work:

- **On the panel:** few. Graph and sensor bar widths (user settings, in px at
  100%), `maxbuttonsize`, `minimumLength` in `taskbarapplet.cpp`, tray icon and
  workspace button sizes to check. Applets need the panel's scale, with a
  notification when it changes.
- **In popups:** many. The volume, battery, devices, clipboard and monitor popups
  hard-code widths, margins and icon sizes in their layouts. Move them to QSS
  where it can express them, otherwise through one shared `px(n)` helper.

Boxes with a maximum height around text (menu rows in `base-circle`, for example)
also need checking with a text size larger than the UI size.

Per-panel size is the smaller job, so it comes first and proves the approach before
the popups are reworked. Both are for 0.17.0.

### Biome

Biome reads the same CSS through `foresttheme`, so the global size needs only a
`[Theme]` scale and text scale in `Biome.conf`, written next to `name` and `accent`. Until then
Biome keeps 100%. The new functions can't be used in `shared.css` or `biome.css`
before Biome is built with a `foresttheme` that resolves them.

### Alternatives considered

- **Explicit `scale(…)` around every length, or named size variables:** more
  control, but every theme has to be rewritten, and a forgotten one is a visual
  bug. Scaling by default needs only the exceptions marked.
- **`em` units:** Qt supports them, but relative to each widget's own font height,
  so size would be tied to font settings and vary between labels. They don't work
  for `font-size`.
- **Size classes (`#panel[size="large"]`):** native QSS, but every theme needs a
  copy of its size rules per step, times orientation.
- **One application stylesheet with rules per panel:** needs every selector
  rewritten, and changes specificity.
- **Scaling the surface (as display scale does):** can't leave hairlines or anything
  else out, or give text its own size.

## Desktop profiles

### What a profile holds

A profile is about how the desktop looks and is laid out, not the user's content
or hardware. An explicit list of keys, so that new settings stay out by default:

| Included | Left alone |
| --- | --- |
| Theme, accent, icon theme, UI and text size | Hotkeys, displays, mounts, autostart |
| Panels: position, size, length, alignment, applets | Taskbar pins, quicklaunch launchers |
| Applet settings (`panel/<id>.conf`), taskbar behaviour (`Taskbar.conf` `[General]`) | Desktop icon positions |
| Menu icon | Notifications, power, clipboard history |
| Fonts and wallpaper: optional when saving | |

### Behaviour

- **A profile is a snapshot.** Applying one copies it into the normal config; later
  changes don't touch it. The page shows the current profile as "modified" and
  offers to update it.
- **Switching never loses anything.** The current setup is saved to a "Previous
  setup" profile first, with an undo bar like the Theme page's.
- **Ready-made profiles** contain only what they need. Applets they share with the
  current setup keep the user's settings for that type of applet (sensor choice,
  clock format).
- Quicklaunch launchers are stored per instance, so carry them over to the new
  profile's quicklaunch, and keep the file if it has none.

### Storage

A directory per profile: `/usr/share/forest/profiles/<id>/` and
`$XDG_DATA_HOME/forest/profiles/<id>/`. Each has a `profile.conf` (name,
description, Forest version and the `Forest.conf` keys) plus `Panel.conf`,
`Taskbar.conf` and `panel/*.conf` in their normal formats.

- **Old profiles need config upgrades too.** `SettingsUpgradeManager` works on the
  live files only, so its steps need to take a config directory; a profile is then
  upgraded from its stored version before it's applied.
- Call them "desktop profiles" in the UI, as display profiles already exist.

### Applying

1. Save the current setup as "Previous setup".
2. Upgrade a temporary copy of the profile and check that its applets and theme
   exist. Leave out missing applets and say so.
3. Write the config files, with `Panel.conf` last.
4. Reload once: panels, then `reloadapplet` for the applets that kept their ID
   (`PanelHost::reload()` keeps those alive with their old settings), then
   stylesheet, Biome and toolkit sync.
5. Delete instance files that are no longer used. Only now, as with removing an
   applet: a live one could write its file back.

This belongs in a library used by `forest-settings`. The theme page's
apply code (`apply_theme_and_accent()`) has to move out of the page for it.

### Ready-made profiles

A few setups in the spirit of other desktops (centred taskbar, top bar and dock, top
bar and left dock), made only from settings that exist. They are starting points, not
copies: don't add features just to match one. Name them descriptively rather than
after trademarks. Ideas that would bring them closer are separate roadmap items.

## Order of work

1. Scaling in `foresttheme` with per-panel size and text size, and panel thickness
   from contents. Add the new functions and unitless values to
   `check_themes_qss.py`, and unit tests.
2. Global UI size: popup and other sizes out of C++, then Biome.
3. Profiles: save, switch and undo, then a few ready-made ones.
