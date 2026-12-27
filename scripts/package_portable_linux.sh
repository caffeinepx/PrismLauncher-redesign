#!/usr/bin/env bash
# Package Prism Launcher (GTK4/Libadwaita Redesign) as:
#   - Portable Linux .tar.gz & .zip
#   - Non-Portable Linux .tar.gz
#   - Linux .AppImage (when appimagetool is available or APPIMAGETOOL is set)
set -euo pipefail

BUILD_DIR="${1:-build}"
OUT_DIR="${2:-dist}"
ARCH="$(uname -m)"
PORTABLE_NAME="PrismLauncher-Linux-GTK4-Portable-${ARCH}"
NONPORTABLE_NAME="PrismLauncher-Linux-GTK4-${ARCH}"
WORK_TMP="$(mktemp -d "${TMPDIR:-/tmp}/prism-pkg-XXXXXX")"
trap 'rm -rf "${WORK_TMP}"' EXIT
STAGE_DIR="${WORK_TMP}/${PORTABLE_NAME}"

echo "==> Packaging ${PORTABLE_NAME} & ${NONPORTABLE_NAME} from ${BUILD_DIR} -> ${OUT_DIR}"

if [[ ! -x "${BUILD_DIR}/prismlauncher" ]]; then
    echo "ERROR: ${BUILD_DIR}/prismlauncher not found or not executable." >&2
    exit 1
fi

mkdir -p "${STAGE_DIR}/bin" \
         "${STAGE_DIR}/lib" \
         "${STAGE_DIR}/plugins/platforms" \
         "${STAGE_DIR}/plugins/tls" \
         "${STAGE_DIR}/plugins/imageformats" \
         "${STAGE_DIR}/plugins/iconengines" \
         "${STAGE_DIR}/share/PrismLauncher" \
         "${STAGE_DIR}/share/applications" \
         "${STAGE_DIR}/share/icons/hicolor/scalable/apps"

# 1. Binary (stripped of debug symbols for compact distribution) & JARs
cp -f "${BUILD_DIR}/prismlauncher" "${STAGE_DIR}/bin/prismlauncher"
chmod +x "${STAGE_DIR}/bin/prismlauncher"
if command -v strip >/dev/null 2>&1; then
    strip --strip-unneeded "${STAGE_DIR}/bin/prismlauncher" || true
fi

# Allow running bin/prismlauncher directly without the wrapper script
cat > "${STAGE_DIR}/bin/qt.conf" <<'EOF'
[Paths]
Plugins = ../plugins
EOF

for jar in NewLaunch.jar NewLaunchLegacy.jar JavaCheck.jar; do
    if [[ -f "${BUILD_DIR}/jars/${jar}" ]]; then
        cp -f "${BUILD_DIR}/jars/${jar}" "${STAGE_DIR}/share/PrismLauncher/${jar}"
    else
        echo "WARNING: Missing ${BUILD_DIR}/jars/${jar}" >&2
    fi
done

cp -f "launcher/qtlogging.ini" "${STAGE_DIR}/share/PrismLauncher/qtlogging.ini"

if [[ -f "program_info/org.prismlauncher.PrismLauncher.svg" ]]; then
    cp -f "program_info/org.prismlauncher.PrismLauncher.svg" \
          "${STAGE_DIR}/share/icons/hicolor/scalable/apps/org.prismlauncher.PrismLauncher.svg"
fi

cat > "${STAGE_DIR}/share/applications/org.prismlauncher.PrismLauncher.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Prism Launcher (GTK4)
GenericName=Minecraft Launcher
Comment=A custom launcher for Minecraft redesigned with GTK4 and Libadwaita.
Exec=PrismLauncher %U
Icon=org.prismlauncher.PrismLauncher
Categories=Game;
Terminal=false
StartupWMClass=org.prismlauncher.PrismLauncher
EOF

# 2. Portable marker & launcher runner script
touch "${STAGE_DIR}/portable.txt"
cat > "${STAGE_DIR}/PrismLauncher" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail

if [[ $EUID -eq 0 ]]; then
    echo "This program should not be run as root!" >&2
    exit 1
fi

LAUNCHER_DIR="$(dirname "$(readlink -f "$0")")"

if [[ -d "${LAUNCHER_DIR}/lib" ]]; then
    export LD_LIBRARY_PATH="${LAUNCHER_DIR}/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
fi
if [[ -d "${LAUNCHER_DIR}/plugins" ]]; then
    export QT_PLUGIN_PATH="${LAUNCHER_DIR}/plugins"
fi
export QT_QPA_PLATFORM=offscreen

chmod +x "${LAUNCHER_DIR}/bin/prismlauncher"

ARGS=()
if [[ -f "${LAUNCHER_DIR}/portable.txt" ]]; then
    ARGS+=("-d" "${LAUNCHER_DIR}")
fi
ARGS+=("$@")

exec -a "${LAUNCHER_DIR}/PrismLauncher" "${LAUNCHER_DIR}/bin/prismlauncher" "${ARGS[@]}"
EOF
chmod +x "${STAGE_DIR}/PrismLauncher"

# 3. Minimal headless Qt6 plugins
QT_PLUGINS=""
if [[ -n "${QT_PLUGIN_PATH:-}" && -d "${QT_PLUGIN_PATH}" ]]; then
    QT_PLUGINS="${QT_PLUGIN_PATH}"
elif [[ -n "${QT_ROOT_DIR:-}" && -d "${QT_ROOT_DIR}/plugins" ]]; then
    QT_PLUGINS="${QT_ROOT_DIR}/plugins"
elif command -v qmake6 >/dev/null 2>&1; then
    QT_PLUGINS="$(qmake6 -query QT_INSTALL_PLUGINS 2>/dev/null || true)"
elif command -v qmake >/dev/null 2>&1; then
    QT_PLUGINS="$(qmake -query QT_INSTALL_PLUGINS 2>/dev/null || true)"
fi
if [[ -z "${QT_PLUGINS}" || ! -d "${QT_PLUGINS}" ]]; then
    for candidate in /usr/lib/x86_64-linux-gnu/qt6/plugins /usr/lib/aarch64-linux-gnu/qt6/plugins /usr/lib64/qt6/plugins /usr/lib/qt6/plugins; do
        if [[ -d "${candidate}" ]]; then
            QT_PLUGINS="${candidate}"
            break
        fi
    done
fi
echo "==> Using Qt6 plugins from: ${QT_PLUGINS}"
copy_plugin() {
    local rel="$1"
    if [[ -f "${QT_PLUGINS}/${rel}" ]]; then
        cp -fL "${QT_PLUGINS}/${rel}" "${STAGE_DIR}/plugins/${rel}"
    else
        echo "WARNING: Qt plugin not found: ${QT_PLUGINS}/${rel}" >&2
    fi
}
copy_plugin "platforms/libqoffscreen.so"
copy_plugin "tls/libqopensslbackend.so"
copy_plugin "iconengines/libqsvgicon.so"
copy_plugin "imageformats/libqsvg.so"
copy_plugin "imageformats/libqjpeg.so"
copy_plugin "imageformats/libqwebp.so"
copy_plugin "imageformats/libqgif.so"
copy_plugin "imageformats/libqico.so"
if [[ ! -f "${STAGE_DIR}/plugins/platforms/libqoffscreen.so" ]]; then
    echo "ERROR: Required Qt plugin platforms/libqoffscreen.so was not bundled." >&2
    exit 1
fi

# 4. Bundle Qt6 & Prism-specific non-base shared libraries (keeping host glibc, GTK4, Libadwaita, Wayland, GL/Mesa)
should_bundle() {
    local base="$1"
    case "${base}" in
        libQt6*.so* | \
        libcmark*.so* | \
        libqrencode*.so* | \
        libarchive*.so* | \
        libicu*.so* | \
        libdouble-conversion*.so* | \
        libb2*.so* | \
        libmd4c*.so* | \
        libpcre2-16*.so* | \
        libzstd*.so* | \
        liblz4*.so* | \
        liblzma*.so* | \
        libcrypto*.so* | \
        libssl*.so* | \
        libwebp*.so* | \
        libsharpyuv*.so* | \
        libbrotli*.so*)
            return 0
            ;;
        *)
            return 1
            ;;
    esac
}

collect_deps() {
    local target="$1"
    ldd "${target}" 2>/dev/null | awk '/=> \// {print $3}' | while read -r libpath; do
        [[ -f "${libpath}" ]] || continue
        local base
        base="$(basename "${libpath}")"
        if should_bundle "${base}" && [[ ! -f "${STAGE_DIR}/lib/${base}" ]]; then
            cp -fL "${libpath}" "${STAGE_DIR}/lib/${base}"
            collect_deps "${libpath}"
        fi
    done
}

collect_deps "${STAGE_DIR}/bin/prismlauncher"
for p in "${STAGE_DIR}"/plugins/*/*.so; do
    [[ -f "${p}" ]] && collect_deps "${p}"
done

# 5. Patch RPATHs cleanly with patchelf if available
if command -v patchelf >/dev/null 2>&1; then
    patchelf --set-rpath '$ORIGIN/../lib' "${STAGE_DIR}/bin/prismlauncher"
    for lib in "${STAGE_DIR}"/lib/*.so*; do
        [[ -f "${lib}" ]] && patchelf --set-rpath '$ORIGIN' "${lib}" 2>/dev/null || true
    done
    for p in "${STAGE_DIR}"/plugins/*/*.so; do
        [[ -f "${p}" ]] && patchelf --set-rpath '$ORIGIN/../../lib' "${p}" 2>/dev/null || true
    done
fi

# 6. Generate manifest.txt matching Prism portable conventions
(
    cd "${STAGE_DIR}"
    find . -mindepth 1 \( -type f -o -type l \) | sed 's|^\./||' | sort > manifest.txt
)

# 7. Create Portable .tar.gz and .zip archives
mkdir -p "${OUT_DIR}"
TAR_OUT="${OUT_DIR}/${PORTABLE_NAME}.tar.gz"
ZIP_OUT="${OUT_DIR}/${PORTABLE_NAME}.zip"
NONPORTABLE_TAR_OUT="${OUT_DIR}/${NONPORTABLE_NAME}.tar.gz"
APPIMAGE_OUT="${OUT_DIR}/${NONPORTABLE_NAME}.AppImage"
rm -f "${TAR_OUT}" "${ZIP_OUT}" "${NONPORTABLE_TAR_OUT}"

tar -C "${WORK_TMP}" -czf "${TAR_OUT}" "${PORTABLE_NAME}"

python3 - "${WORK_TMP}" "${PORTABLE_NAME}" "${ZIP_OUT}" <<'PY'
import os, sys, zipfile
staging_root, pkg_name, zip_out = sys.argv[1], sys.argv[2], sys.argv[3]
pkg_dir = os.path.join(staging_root, pkg_name)
with zipfile.ZipFile(zip_out, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
    for root, dirs, files in os.walk(pkg_dir):
        for fname in sorted(files):
            full = os.path.join(root, fname)
            rel = os.path.relpath(full, staging_root)
            st = os.stat(full)
            zi = zipfile.ZipInfo(rel)
            zi.external_attr = (st.st_mode & 0xFFFF) << 16
            with open(full, "rb") as f:
                zf.writestr(zi, f.read(), compress_type=zipfile.ZIP_DEFLATED)
PY

# 8. Create Non-Portable .tar.gz (stores data in standard ~/.local/share/PrismLauncher)
NONPORTABLE_DIR="${WORK_TMP}/${NONPORTABLE_NAME}"
cp -a "${STAGE_DIR}" "${NONPORTABLE_DIR}"
rm -f "${NONPORTABLE_DIR}/portable.txt"
(
    cd "${NONPORTABLE_DIR}"
    find . -mindepth 1 \( -type f -o -type l \) | sed 's|^\./||' | sort > manifest.txt
)
tar -C "${WORK_TMP}" -czf "${NONPORTABLE_TAR_OUT}" "${NONPORTABLE_NAME}"

# 9. Create AppImage when appimagetool is available
APPIMAGETOOL_BIN="${APPIMAGETOOL:-$(command -v appimagetool || true)}"
if [[ -n "${APPIMAGETOOL_BIN}" && -x "${APPIMAGETOOL_BIN}" ]]; then
    APPDIR="${WORK_TMP}/PrismLauncher.AppDir"
    mkdir -p "${APPDIR}/usr"
    cp -a "${NONPORTABLE_DIR}/bin" "${NONPORTABLE_DIR}/lib" "${NONPORTABLE_DIR}/plugins" "${NONPORTABLE_DIR}/share" "${APPDIR}/usr/"
    cp -f "${NONPORTABLE_DIR}/share/applications/org.prismlauncher.PrismLauncher.desktop" "${APPDIR}/org.prismlauncher.PrismLauncher.desktop"
    if [[ -f "${NONPORTABLE_DIR}/share/icons/hicolor/scalable/apps/org.prismlauncher.PrismLauncher.svg" ]]; then
        cp -f "${NONPORTABLE_DIR}/share/icons/hicolor/scalable/apps/org.prismlauncher.PrismLauncher.svg" "${APPDIR}/org.prismlauncher.PrismLauncher.svg"
    fi
    # appimagetool requires .DirIcon to be a PNG; an SVG symlink is rejected.
    if [[ -f "program_info/org.prismlauncher.PrismLauncher_256.png" ]]; then
        cp -f "program_info/org.prismlauncher.PrismLauncher_256.png" "${APPDIR}/org.prismlauncher.PrismLauncher.png"
        ln -sf "org.prismlauncher.PrismLauncher.png" "${APPDIR}/.DirIcon"
    fi
    cat > "${APPDIR}/AppRun" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
HERE="$(dirname "$(readlink -f "$0")")"
export LD_LIBRARY_PATH="${HERE}/usr/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
export QT_PLUGIN_PATH="${HERE}/usr/plugins"
export QT_QPA_PLATFORM=offscreen
exec "${HERE}/usr/bin/prismlauncher" "$@"
EOF
    chmod +x "${APPDIR}/AppRun"
    rm -f "${APPIMAGE_OUT}"
    ARCH="${ARCH}" APPIMAGE_EXTRACT_AND_RUN=1 "${APPIMAGETOOL_BIN}" --no-appstream "${APPDIR}" "${APPIMAGE_OUT}"
fi

ls -lh "${TAR_OUT}" "${ZIP_OUT}" "${NONPORTABLE_TAR_OUT}"
[[ -f "${APPIMAGE_OUT}" ]] && ls -lh "${APPIMAGE_OUT}" || true

# Keep dist/staging/<PORTABLE_NAME> updated in-place if present (without deleting user portable data inside it)
LIVE_STAGE="${OUT_DIR}/staging/${PORTABLE_NAME}"
if [[ -d "${LIVE_STAGE}" ]]; then
    cp -rf --remove-destination "${STAGE_DIR}/bin" "${STAGE_DIR}/lib" "${STAGE_DIR}/plugins" "${STAGE_DIR}/share" "${STAGE_DIR}/PrismLauncher" "${STAGE_DIR}/manifest.txt" "${LIVE_STAGE}/"
    echo "==> Synced updated binaries into ${LIVE_STAGE}"
fi

echo "==> Done!"
