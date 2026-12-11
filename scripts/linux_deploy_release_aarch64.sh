#!/bin/bash
# ── Linux aarch64 AppImage from a cross build: AppDir from readelf, squashfs + AppImage type2 runtime ──

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

# ── Inputs ──

BUILD_DIR="${BUILD_DIR:-$ROOT_DIR/build/arm64}"
OUT_DIR="${OUT_DIR:-$ROOT_DIR/out_aarch64}"
: "${QT_ARM64_DIR:?set QT_ARM64_DIR to the Qt 6.8.3 gcc_arm64 kit the app was built with}"
: "${QT_HOST_DIR:?set QT_HOST_DIR to the Qt 6.8.3 gcc_64 kit (host qmlimportscanner)}"
: "${KOGGER_SYSROOT:?set KOGGER_SYSROOT to the arm64 sysroot the app was built against}"
READELF="${READELF:-readelf}"
STRIP="${STRIP:-llvm-strip-18}"

RUNTIME_URL="https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-aarch64"
RUNTIME_SHA256="${APPIMAGE_RUNTIME_SHA256:-00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444}"
RUNTIME="${APPIMAGE_RUNTIME:-$OUT_DIR/runtime-aarch64}"

BIN="$BUILD_DIR/KoggerApp"
ICON="$ROOT_DIR/resources/icons/app/kogger_app.png"
APPDIR="$OUT_DIR/AppDir"

VERSION="$(tr -d '\r\n' < "$ROOT_DIR/resources/version.txt")"
if ! printf '%s' "$VERSION" | grep -qE '^[0-9]+\.[0-9]+\.[0-9]+$'; then
    echo "ERROR: invalid version in resources/version.txt: '$VERSION'" >&2
    exit 1
fi
OUTPUT="KoggerApp-${VERSION}-aarch64.AppImage"

PLUGINS=(
    platforms/libqxcb.so
    platforms/libqwayland-egl.so
    platforms/libqwayland-generic.so
    platforms/libqeglfs.so
    'xcbglintegrations/*.so'
    'wayland-graphics-integration-client/*.so'
    'wayland-shell-integration/*.so'
    'wayland-decoration-client/*.so'
    egldeviceintegrations/libqeglfs-kms-integration.so
    'generic/*.so'
    'platforminputcontexts/*.so'
    'imageformats/*.so'
    'iconengines/*.so'
    'tls/*.so'
    'networkinformation/*.so'
    'position/*.so'
    sqldrivers/libqsqlite.so
    multimedia/libffmpegmediaplugin.so
)

SYSTEM_LIBS=(
    ld-linux-aarch64.so.1 libanl.so.1 libBrokenLocale.so.1 libcidn.so.1 libc.so.6 libdl.so.2
    libm.so.6 libmvec.so.1 libnss_compat.so.2 libnss_dns.so.2 libnss_files.so.2 libnss_hesiod.so.2
    libnss_nisplus.so.2 libnss_nis.so.2 libpthread.so.0 libresolv.so.2 librt.so.1 libthread_db.so.1
    libutil.so.1 libstdc++.so.6 libgcc_s.so.1
    libGL.so.1 libEGL.so.1 libGLESv2.so.2 libGLdispatch.so.0 libGLX.so.0 libOpenGL.so.0
    libdrm.so.2 libglapi.so.0 libgbm.so.1
    libxcb.so.1 libX11.so.6 libX11-xcb.so.1 libxcb-dri3.so.0 libxcb-dri2.so.0 libICE.so.6 libSM.so.6
    libwayland-client.so.0
    libasound.so.2 libjack.so.0 libpipewire-0.3.so.0
    libfontconfig.so.1 libfreetype.so.6 libharfbuzz.so.0 libfribidi.so.0
    libcom_err.so.2 libexpat.so.1 libgpg-error.so.0 libusb-1.0.so.0 libuuid.so.1 libz.so.1 libgmp.so.10
)

# ── Checks ──

for tool in "$READELF" patchelf mksquashfs sha256sum python3 curl "$STRIP"; do
    command -v "$tool" >/dev/null || { echo "ERROR: '$tool' not found" >&2; exit 1; }
done
[ -f "$BIN" ] || { echo "ERROR: no binary at $BIN" >&2; exit 1; }
"$READELF" -h "$BIN" | grep 'AArch64' >/dev/null || { echo "ERROR: $BIN is not an AArch64 binary" >&2; exit 1; }
"$READELF" -h "$QT_ARM64_DIR/lib/libQt6Core.so.6" 2>/dev/null | grep 'AArch64' >/dev/null \
    || { echo "ERROR: $QT_ARM64_DIR is not an aarch64 Qt kit (no AArch64 lib/libQt6Core.so.6)" >&2; exit 1; }
[ -x "$QT_HOST_DIR/libexec/qmlimportscanner" ] || { echo "ERROR: no qmlimportscanner in $QT_HOST_DIR/libexec" >&2; exit 1; }
[ -d "$KOGGER_SYSROOT/usr/lib/aarch64-linux-gnu" ] || { echo "ERROR: $KOGGER_SYSROOT is not an aarch64 sysroot" >&2; exit 1; }

mkdir -p "$OUT_DIR"
if [ ! -f "$RUNTIME" ]; then
    echo "==> Downloading $RUNTIME_URL"
    curl -fL -o "$RUNTIME" "$RUNTIME_URL"
fi
echo "$RUNTIME_SHA256  $RUNTIME" | sha256sum -c --quiet - \
    || { echo "ERROR: $RUNTIME does not match the pinned SHA-256; delete it to download again" >&2; exit 1; }

# ── AppDir: binary, qt.conf, desktop entry, icon ──

echo "==> AppDir $APPDIR"
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib" "$APPDIR/usr/plugins" "$APPDIR/usr/qml" \
         "$APPDIR/usr/share/applications" "$APPDIR/usr/share/icons/hicolor/512x512/apps"

cp "$BIN" "$APPDIR/usr/bin/KoggerApp"
"$STRIP" --strip-all "$APPDIR/usr/bin/KoggerApp"
patchelf --set-rpath '$ORIGIN/../lib' "$APPDIR/usr/bin/KoggerApp"

cat > "$APPDIR/usr/bin/qt.conf" << 'EOF'
[Paths]
Prefix = ..
Plugins = plugins
QmlImports = qml
EOF

cat > "$APPDIR/usr/share/applications/KoggerApp.desktop" << 'EOF'
[Desktop Entry]
Type=Application
Name=KoggerApp
Exec=KoggerApp
Icon=kogger_app
Categories=Utility;
EOF
cp "$APPDIR/usr/share/applications/KoggerApp.desktop" "$APPDIR/KoggerApp.desktop"
cp "$ICON" "$APPDIR/usr/share/icons/hicolor/512x512/apps/kogger_app.png"
cp "$ICON" "$APPDIR/kogger_app.png"
ln -s kogger_app.png "$APPDIR/.DirIcon"
ln -s usr/bin/KoggerApp "$APPDIR/AppRun"

# ── Qt plugins ──

echo "==> Qt plugins"
shopt -s nullglob
for pattern in "${PLUGINS[@]}"; do
    matches=("$QT_ARM64_DIR"/plugins/$pattern)
    [ ${#matches[@]} -gt 0 ] || { echo "ERROR: no plugin matches $pattern" >&2; exit 1; }
    for src in "${matches[@]}"; do
        rel="${src#"$QT_ARM64_DIR"/plugins/}"
        mkdir -p "$APPDIR/usr/plugins/$(dirname "$rel")"
        cp "$src" "$APPDIR/usr/plugins/$rel"
    done
done
shopt -u nullglob

# ── QML modules ──

echo "==> QML modules"
"$QT_HOST_DIR/libexec/qmlimportscanner" -rootPath "$ROOT_DIR/qml" -exclude "$ROOT_DIR/qml/legacy_qml" \
    -importPath "$QT_ARM64_DIR/qml" > "$OUT_DIR/qml-imports.json"
python3 - "$QT_ARM64_DIR/qml" "$OUT_DIR/qml-imports.json" > "$OUT_DIR/qml-modules.txt" << 'EOF'
import json, os, sys
root = os.path.realpath(sys.argv[1])
dirs = set()
for entry in json.load(open(sys.argv[2])):
    path = entry.get("path")
    if entry.get("type") == "module" and path:
        path = os.path.realpath(path)
        if path == root or path.startswith(root + os.sep):
            dirs.add(os.path.relpath(path, root))
print("\n".join(sorted(dirs)))
EOF
while IFS= read -r rel; do
    [ -n "$rel" ] || continue
    mkdir -p "$APPDIR/usr/qml/$rel"
    find "$QT_ARM64_DIR/qml/$rel" -maxdepth 1 -type f -exec cp -t "$APPDIR/usr/qml/$rel" {} +
done < "$OUT_DIR/qml-modules.txt"
echo "    $(wc -l < "$OUT_DIR/qml-modules.txt") modules"

# ── Shared libraries: NEEDED closure, system libraries left to the target ──

echo "==> Shared libraries"
declare -A SYSTEM=()
for lib in "${SYSTEM_LIBS[@]}"; do SYSTEM[$lib]=1; done
LIB_DIRS=("$QT_ARM64_DIR/lib"
          "$KOGGER_SYSROOT/usr/lib/aarch64-linux-gnu"
          "$KOGGER_SYSROOT/usr/lib/aarch64-linux-gnu/pulseaudio"
          "$KOGGER_SYSROOT/usr/lib")
needed() { "$READELF" -d "$1" 2>/dev/null | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'; }
queue=("$APPDIR/usr/bin/KoggerApp")
while IFS= read -r -d '' f; do queue+=("$f"); done < <(find "$APPDIR/usr/plugins" "$APPDIR/usr/qml" -name '*.so*' -type f -print0)
missing=()
while [ ${#queue[@]} -gt 0 ]; do
    elf="${queue[0]}"; queue=("${queue[@]:1}")
    for lib in $(needed "$elf"); do
        [ -z "${SYSTEM[$lib]:-}" ] || continue
        [ ! -e "$APPDIR/usr/lib/$lib" ] || continue
        src=""
        for d in "${LIB_DIRS[@]}"; do
            if [ -e "$d/$lib" ]; then src="$d/$lib"; break; fi
        done
        if [ -z "$src" ]; then missing+=("$lib (needed by ${elf#"$APPDIR"/})"); continue; fi
        cp -L "$src" "$APPDIR/usr/lib/$lib"
        chmod u+w "$APPDIR/usr/lib/$lib"
        patchelf --set-rpath '$ORIGIN' "$APPDIR/usr/lib/$lib"
        queue+=("$APPDIR/usr/lib/$lib")
    done
done
if [ ${#missing[@]} -gt 0 ]; then
    printf 'ERROR: unresolved library: %s\n' "${missing[@]}" >&2
    exit 1
fi
echo "    $(find "$APPDIR/usr/lib" -type f | wc -l) libraries bundled"

# ── AppImage ──

echo "==> $OUTPUT"
export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git -C "$ROOT_DIR" log -1 --format=%ct 2>/dev/null || echo 0)}"
rm -f "$OUT_DIR/AppDir.squashfs" "$OUT_DIR/$OUTPUT"
mksquashfs "$APPDIR" "$OUT_DIR/AppDir.squashfs" -comp zstd -b 128K -root-owned -noappend -quiet
cat "$RUNTIME" "$OUT_DIR/AppDir.squashfs" > "$OUT_DIR/$OUTPUT"
rm -f "$OUT_DIR/AppDir.squashfs"
chmod +x "$OUT_DIR/$OUTPUT"

ls -l "$OUT_DIR/$OUTPUT"
sha256sum "$OUT_DIR/$OUTPUT"
