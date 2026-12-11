# Cross-Toolkit Theming

Research and status notes on making third-party Qt, GTK and other apps match
Forest/Biome. See "Current status" for what's implemented and where gaps remain,
and "Direction" for the longer-term plan.

## Current status

Implemented (colors, accent, icons, fonts — control shapes are unscheduled):

- **Shared theme format (`library/forest-theme`, `forest-theme-devel`):**
  parses `theme.conf` (`parent_themes`, `[Palette]`, `color_scheme`) and
  per-layer QSS. Shared by Forest (`fstyleloader`), the Qt platform-theme
  plugin, and Biome (`[Theme] dir/name/accent` in `Biome.conf`, styling
  decorations and Alt-Tab/snap highlights live).
- **Qt 6 (`platformtheme/`, `QT_QPA_PLATFORMTHEME=forest`, replacing `qt6ct`):**
  watches `Forest.conf` (`theme`, `accent_color`, `icon_theme`, `[fonts]`) and live-reloads
  `QPalette` (including `Highlight`, `Accent`, contrasting `HighlightedText`,
  and derived `Inactive`/`Disabled` roles), `colorScheme()`, fonts, icon theme,
  and symbolic / `current-color-scheme` SVG icon recoloring (`ForestIconEngine`).
- **Settings UI:** Appearance → Theme (theme list, hover-pausing Undo bar,
  optional dark/light icon theme pairing, accent presets, custom RGB colour
  picker, reset to theme default), Appearance → Icons, and Appearance → Fonts
  (interface and monospace fonts with live previews).
- **GTK / portal sync (`library/fstyleloader/toolkitsync.h`):** writes GSettings
  (`org.gnome.desktop.interface` `color-scheme`, nearest GNOME `accent-color`,
  `gtk-theme`, `icon-theme`, `font-name`, `document-font-name`, `monospace-font-name`),
  `gtk-3.0/settings.ini`, `gtk-4.0/settings.ini`, and `.gtkrc-2.0`.

Known gaps in the colors/accent stage:

- **GTK 4 / libadwaita / Flatpak / browsers accent colour:** `xdg-desktop-portal-gtk`
  (1.15.3) only exposes `color-scheme` and `contrast` on
  `org.freedesktop.appearance` — it omits `accent-color`. Because libadwaita and
  GTK 4 prefer the portal over GSettings whenever `xdg-desktop-portal` is
  running (only falling back to `org.gnome.desktop.interface accent-color` with
  `ADW_DISABLE_PORTAL=1`), they report `system-supports-accent-colors = false`
  and stay blue. Fixing this (and supporting arbitrary RGB rather than GNOME's
  9-colour enum) requires a Forest `org.freedesktop.impl.portal.Settings`
  backend (tracked in `docs/roadmap.md`).
- **GTK 3 accent colour:** GTK 3's built-in `Adwaita` / `Adwaita-dark` hardcodes
  literal `#15539e` / `#3584e4` blue hex values throughout its CSS and does not
  read `accent-color`. GTK 3 apps (e.g. `gnome-disks`) stay blue on built-in
  Adwaita until paired with a recolorable GTK 3 theme (such as `adw-gtk3` or a
  Forest GTK 3 theme).

`usr/share/themes/Forest/` is a legacy GTK2 `gtkrc`; GTK2 is obsolete, so it
isn't a useful starting point for future GTK3/GTK4 themes.

## Direction

- **Colors first:** light/dark (and an accent) reaching every toolkit.
- **Control shapes later:** a real Qt style + GTK3/GTK4 stylesheets.
- **libadwaita: colors only.** The other options are recorded below.
- **One source of truth:** define design tokens (colors, radii, spacing,
  borders) once and generate Forest QSS, the Qt palette/style constants,
  GTK3/GTK4 SCSS variables, libadwaita color overrides and Biome's decoration
  colors from them, so Round/Circle × Dark/Light stay in sync.

## Qt

Three layers; QSS only covers part of one:

1. **QStyle** draws every control (Fusion, Breeze, Kvantum are QStyles).
2. **QPalette** holds the colors the style draws with.
3. **QPlatformTheme plugin** is loaded by every Qt app
   (`QT_QPA_PLATFORMTHEME`) and supplies style, palette, fonts, icon theme,
   color scheme and file dialogs. KDE (plasma-integration), LXQt
   (lxqt-qtplugin) and qt6ct work this way.

Why QSS is the weak option for other people's apps:

- It has to be injected into every app somehow, and conflicts with apps that
  call `setStyleSheet` themselves.
- Styling is all-or-nothing per control: style part of a scrollbar and Qt
  stops drawing the rest natively. Some widgets are poorly supported (tree
  branch indicators, combo popups, dock widgets). It also costs performance.
- QtQuick/QML apps (many KDE apps) ignore QSS. They only follow a QStyle via
  `qqc2-desktop-style`.

Options for the control-shape stage:

- **`QProxyStyle` over Fusion** (C++), overriding only the controls that
  should differ. Full control, no extra dependency. Preferred.
- **Kvantum theme**: SVG + config driving an existing Qt style engine.
  Faster to start, less precise, adds a dependency.

Either way, deliver it through the existing **Forest platform-theme plugin**
(`platformtheme/`, which already handles palette, accent, color scheme, fonts,
icon theme and symbolic icon recoloring). Forest's own apps could then drop much
of their QSS for standard controls and keep QSS for Forest-specific widgets
(panel, desk buttons, etc).

For the implemented colors stage, the platform theme provides the palette and
color scheme and Fusion draws with them.

## GTK

- **GTK2** had C theme engines. **GTK3 removed them**: GTK3 and GTK4 themes
  are pure CSS plus image assets. No engine code is needed.
- Themes are usually SCSS with color/size variables compiled to CSS (Adwaita,
  Arc, adw-gtk3). Start by forking Adwaita's SCSS or adw-gtk3 rather than
  from scratch.
- GTK3 and GTK4 use different CSS node names, so it's effectively two
  stylesheets to maintain.
- Plain GTK3/GTK4 apps use the theme named by `gtk-theme-name` (gsettings /
  `settings.ini` / portal). Built-in GTK3 `Adwaita` / `Adwaita-dark` bakes
  literal blue hex values (`#15539e`, `#3584e4`) into its CSS rather than
  reading `accent-color` or a single `@theme_selected_bg_color` variable, so
  GTK3 apps need a recolorable theme (e.g. `adw-gtk3` or a Forest theme) to
  follow the accent color.

### libadwaita

Most GNOME apps now use libadwaita, which builds in its own stylesheet and
ignores the GTK theme name. Options, most to least supported:

1. **Officially supported:** color scheme (dark/light), accent color
   (libadwaita 1.6+) and contrast, read from the xdg-desktop-portal Settings
   interface. **This is the chosen approach.** Note that when
   `xdg-desktop-portal` is running, libadwaita reads `accent-color` from the
   portal and ignores GSettings; since `xdg-desktop-portal-gtk` omits
   `org.freedesktop.appearance` `accent-color`, a Forest Settings portal
   backend is required for libadwaita accents to actually apply.
2. **`~/.config/gtk-4.0/gtk.css` recoloring:** layered on top of libadwaita's
   stylesheet; redefining its named colors (`window_bg_color`,
   `headerbar_bg_color`, etc.) is fairly robust. Unsupported but low-risk.
3. **Shape/layout overrides** in that same file (or `GTK_THEME`): fragile and
   unsupported; maintainers report widgets becoming hard to see or invisible.
4. **Patched libadwaita:** Linux Mint forked it to restore theming. Only
   realistic at the distro level, and an ongoing maintenance burden.

## Everything else

- **Titlebars** are probably the most visible inconsistency. GTK/libadwaita
  apps draw their own (headerbars) and won't take Biome's. Qt and other SSD
  apps get Biome's decorations via `xdg-decoration`, styled directly from
  Forest themes (`biome.css` + `shared.css` + `[Theme] accent`).
- **Electron/Chromium, Firefox** mostly read color scheme and accent from the
  portal/GTK settings. Page content is the app's own.
- **Flatpak**: host themes aren't visible in the sandbox. A GTK theme must be
  published as a Flatpak extension (`org.gtk.Gtk3theme.*`); Qt styles
  likewise.
- **Icons, cursors, fonts** follow freedesktop/fontconfig standards across
  toolkits, so they're cheap.
- **Delivering settings on Wayland:** GTK and Qt both read `color-scheme`,
  `accent-color` and `contrast` (`org.freedesktop.appearance`) from the
  portal Settings interface. Today `toolkitsync.h` + `xdg-desktop-portal-gtk`
  only delivers `color-scheme` and `contrast` on that interface (not
  `accent-color`); a Forest Settings portal backend (on the roadmap) will cover
  all three, including arbitrary RGB accents. That's the standard interface, so
  it fits the Forest/Biome decoupling goal.

## Achievable tiers

| Tier | Coverage | Cost |
|---|---|---|
| Colors (palette, accent, dark/light) | Nearly everything, libadwaita included | Low |
| Control shapes/metrics | Qt Widgets, GTK3, plain GTK4; partial for QtQuick; libadwaita only via fragile overrides | Medium–high, ongoing (mostly GTK) |
| Pixel-identical | Not achievable on Linux | — |

## Sources

- [Why and how libadwaita prevents theming (GNOME Discourse)](https://discourse.gnome.org/t/why-and-how-libadwaita-prevents-theming/17079/31)
- [libadwaita #215: adw_init overriding the stylesheet](https://gitlab.gnome.org/GNOME/libadwaita/-/issues/215)
- [Linux Mint forks libadwaita to add theme support (OSNews)](https://www.osnews.com/story/142412/linux-mint-forks-gnomes-libadwaita-to-add-theme-support/)
- [gnome theming is not dead](https://tgrush.bearblog.dev/gnome-theming-is-not-dead/)
- [xdg-desktop-portal 1.18 accent color (Phoronix)](https://www.phoronix.com/news/Flatpak-1.18-Released)
- [GtkSettings:gtk-accent-color](https://docs.gtk.org/gtk4/property.Settings.gtk-accent-color.html)
- [Qt qxdgdesktopportaltheme.cpp](https://contribute.qt-project.org/doc/d8/db1/qxdgdesktopportaltheme_8cpp_source.html)
- [Chromium dark_mode_manager_linux.cc](https://chromium.googlesource.com/chromium/src.git/+/main/ui/linux/dark_mode_manager_linux.cc)
