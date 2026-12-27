<div align="center">

<img src="icon.png" width="120" alt="Prism Launcher GTK4 icon">

# Prism Launcher Redesign

**A GTK4 & Libadwaita fork of Prism Launcher for Linux.**

<a href="LICENSE"><img alt="GPL-3.0 license" src="https://img.shields.io/github/license/caffeinepx/PrismLauncher-redesign"></a>
<img alt="Linux" src="https://img.shields.io/badge/platform-Linux-FCC624?logo=linux&logoColor=black">
<img alt="GTK4" src="https://img.shields.io/badge/GTK4-Libadwaita-4A86CF?logo=gtk&logoColor=white">
<img alt="C++23" src="https://img.shields.io/badge/built%20with-C%2B%2B23-00599C?logo=cplusplus&logoColor=white">

</div>

A Linux GTK4 / Libadwaita redesign fork of [Prism Launcher](https://prismlauncher.org). Same Prism backend underneath, with a native GTK4 frontend, split-pane instance view, and switchable icon packs.

This fork is not affiliated with or endorsed by Prism Launcher or MultiMC.

[Previews](#previews) · [What's in this fork](#whats-in-this-fork) · [Downloads](#downloads) · [Building](#building) · [Credits](#credits) · [License](#license)

## Previews

<table>
<tr>
<td width="50%" align="center"><img src="docs/previews/gtk-dark.jpg" alt="GTK dark theme with transparent GTK theme and orange accent" width="100%"><br><sub>GTK theme (dark, follows transparent GTK themes and system accent)</sub></td>
<td width="50%" align="center"><img src="docs/previews/gtk-light.jpg" alt="GTK light theme" width="100%"><br><sub>GTK theme (light)</sub></td>
</tr>
<tr>
<td colspan="2" align="center"><img src="docs/previews/classicprism.png" alt="ClassicPrism dark glass and lime theme" width="80%"><br><sub>ClassicPrism (dark frosted glass + lime accent)</sub></td>
</tr>
</table>

## What's in this fork

- **GTK** *(default)* and **ClassicPrism** appearance presets. GTK follows your system color scheme, accent, and GTK4 theme; ClassicPrism adds dark frosted glass (GTK 4.24 Wayland `backdrop-filter`) with blur and opacity sliders.
- **Icon packs**: Solar, Plumpy, MD3 (Rounded), and Iconsax built in, hot-swappable in Settings → Appearance. Custom white-alpha PNG packs can be dropped into `iconpacks/`.
- **Instance grid & inspector**: collapsible groups, inline search (`Ctrl+F`), drag-and-drop `.zip`/`.mrpack` import, 3D skin bust account switcher, and a live instance icon size slider.
- **Full Prism backend**: Modrinth and CurseForge modpack / mod / resource / shader browsers, Fabric / NeoForge / Forge / Quilt / LiteLoader installers, Microsoft and offline accounts, skin manager, console logs, and Linux GameMode / MangoHud / DRI_PRIME toggles.

## Downloads

Linux `x86_64` builds are on the [Releases](https://github.com/caffeinepx/PrismLauncher-redesign/releases) page:

- **Portable** (`.tar.gz` / `.zip`): extract and run `./PrismLauncher` (keeps data in the extracted folder).
- **Non-Portable** (`.tar.gz`): extract and run `./PrismLauncher` (stores data in `~/.local/share/PrismLauncher`).
- **AppImage**: `chmod +x` and run directly.

Linux-only — the GTK4 frontend uses Qt6's Linux GLib event loop (`QEventDispatcherGlib`), so Windows and macOS are not targeted.

## Building

Requires CMake ≥ 3.22, Ninja, a C++23 compiler (GCC 13+ / Clang 17+), JDK 17, `gtk4`, `libadwaita-1`, `qt6-base`, `qt6-networkauth`, `qt6-svg`, `extra-cmake-modules`, `cmark`, `libarchive`, `qrencode`, `tomlplusplus`, and `zlib`.

```sh
git submodule update --init --recursive
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DLauncher_GTK4_UI=ON
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure

# Package Portable (.tar.gz / .zip), Non-Portable (.tar.gz), and AppImage (if appimagetool is installed)
./scripts/package_portable_linux.sh build dist
```

## Credits

- Upstream [Prism Launcher](https://prismlauncher.org) and MultiMC.
- Built-in icon packs (Plumpy, MD3, Solar, Iconsax) from Iconify / Icons8 via [zen-material](https://github.com/caffeinepx/zen-material-theme) — see [`launcher/ui_gtk/resources/iconpacks/README.md`](launcher/ui_gtk/resources/iconpacks/README.md) for per-pack credits.

## License

GPL-3.0-only. See [LICENSE](LICENSE).
