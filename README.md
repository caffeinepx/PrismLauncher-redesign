<p align="center">
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="/program_info/org.prismlauncher.PrismLauncher.logo-darkmode.svg">
  <source media="(prefers-color-scheme: light)" srcset="/program_info/org.prismlauncher.PrismLauncher.logo.svg">
  <img alt="Prism Launcher GTK4" src="/program_info/org.prismlauncher.PrismLauncher.logo.svg" width="36%">
</picture>
</p>

<h1 align="center">Prism Launcher — GTK4 / Libadwaita Redesign</h1>

<p align="center">
  A native <b>GTK4 &amp; Libadwaita</b> Linux GUI fork of Prism Launcher featuring a modern split-pane instance grid, glass inspector, switchable icon packs, and full Prism Launcher backend compatibility.
  <br /><br />
  <i>This is an independent community fork of Prism Launcher (itself a fork of MultiMC) and is not affiliated with or endorsed by either project.</i>
</p>

## Previews

### GTK Theme (Dark & Transparent GTK Themes)
![GTK Dark Theme Preview](docs/previews/gtk-dark.jpg)

### GTK Theme (Light)
![GTK Light Theme Preview](docs/previews/gtk-light.jpg)

### ClassicPrism Theme (Dark Glass + Lime)
![ClassicPrism Theme Preview](docs/previews/classicprism.png)

## Highlights

- **Native GTK4 & Libadwaita UI for Linux**: Respects your desktop window controls, dark/light color scheme, system accent color, and transparent GTK themes out of the box.
- **Two Built-in Appearance Presets**:
  - **GTK** *(default)* — pure native GTK4/Libadwaita following your system theme.
  - **ClassicPrism** — dark frosted glass (with GTK 4.24 Wayland `backdrop-filter` blur & opacity controls) + signature Prism lime accent.
- **Switchable & Custom Icon Packs**: Ships with **Solar**, **Plumpy**, **MD3 (Material Rounded)**, and **Iconsax** packs (live hot-swappable in Settings → Appearance), plus support for dropping custom white-alpha PNG packs into `iconpacks/`.
- **Customizable Instance Grid**: Collapsible groups, inline search (`Ctrl+F`), drag-and-drop `.zip`/`.mrpack` import, 3D skin bust account overlay, and a live **Instance Icon Size** slider.
- **Full Prism Launcher Functionality**: Modrinth & CurseForge modpack and mod/resource/shader browsers, Fabric/NeoForge/Forge/Quilt/LiteLoader installers, Microsoft & Offline accounts, skin manager, console logs, and Linux performance toggles (GameMode, MangoHud, DRI_PRIME).

## Downloads

Prebuilt Linux packages (**Portable `.tar.gz` / `.zip`**, **Non-Portable `.tar.gz`**, and **AppImage**) are published on the [Releases](https://github.com/caffeinepx/PrismLauncher-redesign/releases) page.

- **Portable**: Extract and run `./PrismLauncher` (stores all data in the extracted folder).
- **Non-Portable**: Extract and run `./PrismLauncher` (stores data in `~/.local/share/PrismLauncher`).
- **AppImage**: `chmod +x PrismLauncher-Linux-GTK4-*.AppImage` and run directly.

> **Platform note**: This fork targets **Linux** (`GTK4`, `Libadwaita`, and Qt6's Linux GLib event-loop integration). Windows and macOS are not targeted by the GTK4 frontend.

## Building from Source (Linux)

### Dependencies
- CMake ≥ 3.22, Ninja, C++23 compiler (GCC 13+ / Clang 17+), JDK 17 (for launcher helper JARs)
- `gtk4` (≥ 4.14; 4.24+ for native Wayland backdrop blur), `libadwaita-1` (≥ 1.5; 1.6+ for live system accent)
- `qt6-base`, `qt6-networkauth`, `qt6-svg`, `extra-cmake-modules`, `cmark`, `libarchive`, `qrencode`, `tomlplusplus`, `zlib`

### Configure, Build & Package

```bash
git submodule update --init --recursive
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DLauncher_GTK4_UI=ON
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure

# Optional: build portable, non-portable & AppImage packages into dist/
./scripts/package_portable_linux.sh build dist
```

## Credits & License

- Built on top of [Prism Launcher](https://prismlauncher.org) and MultiMC.
- Built-in icon packs (**Solar**, **Plumpy**, **MD3**, **Iconsax**) sourced from Iconify / Icons8 following the [zen-material](https://github.com/zen-browser) white-alpha PNG convention.
- Licensed under **GPL-3.0-only** ([LICENSE](LICENSE)). Logos and related assets are under CC BY-SA 4.0.
