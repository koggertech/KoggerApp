#!/bin/bash
# ── Linux AppImage (x86_64, aarch64): AppDir from readelf, squashfs + AppImage type2 runtime ──

set -euo pipefail

# ── Tool output is parsed: untranslated messages regardless of the user's locale ──
export LC_ALL=C.UTF-8

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

die() { echo "ERROR: $*" >&2; exit 1; }

# ── Inputs ──

BUILD_DIR="${BUILD_DIR:-$ROOT_DIR/build/Desktop_Qt_6_8_3-Release}"
READELF="${READELF:-readelf}"

BIN="$BUILD_DIR/KoggerApp"
ICON="$ROOT_DIR/resources/icons/app/kogger_app.png"
[ -f "$BIN" ] || die "no binary at $BIN; set BUILD_DIR to the build directory"

if [ -z "${QT_DIR:-}" ]; then
    IFS=: read -ra build_rpath <<< "$("$READELF" -d "$BIN" | sed -nE 's/.*\((RUNPATH|RPATH)\).*\[(.*)\]/\2/p' | head -1)"
    for dir in "${build_rpath[@]}"; do
        if [ -e "$dir/libQt6Core.so.6" ]; then QT_DIR="$(dirname "$dir")"; break; fi
    done
    [ -n "${QT_DIR:-}" ] || die "$BIN has no RUNPATH to a Qt kit; set QT_DIR to the Qt 6.8.3 kit it was built with"
fi

machine() { "$READELF" -h "$1" 2>/dev/null | sed -n 's/^ *Machine: *//p'; }
case "$(machine "$BIN")" in
    "Advanced Micro Devices X86-64")
        ARCH=x86_64
        LOADER=ld-linux-x86-64.so.2
        PINNED_RUNTIME_SHA256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
        DEFAULT_OUT_DIR="$ROOT_DIR/out_x64" ;;
    AArch64)
        ARCH=aarch64
        LOADER=ld-linux-aarch64.so.1
        PINNED_RUNTIME_SHA256=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444
        DEFAULT_OUT_DIR="$ROOT_DIR/out_aarch64" ;;
    *) die "$BIN: unsupported machine '$(machine "$BIN")'" ;;
esac
TRIPLET="$ARCH-linux-gnu"

if [ "$ARCH" = "$(uname -m)" ]; then
    QT_HOST_DIR="${QT_HOST_DIR:-$QT_DIR}"
    KOGGER_SYSROOT="${KOGGER_SYSROOT:-/}"
else
    : "${QT_HOST_DIR:?set QT_HOST_DIR to the host Qt 6.8.3 kit (qmlimportscanner) for a cross build}"
    : "${KOGGER_SYSROOT:?set KOGGER_SYSROOT to the $ARCH sysroot the binary was built against}"
fi
SYSROOT="${KOGGER_SYSROOT%/}"

OUT_DIR="${OUT_DIR:-$DEFAULT_OUT_DIR}"
APPDIR="$OUT_DIR/AppDir"
RUNTIME_URL="https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-$ARCH"
RUNTIME_SHA256="${APPIMAGE_RUNTIME_SHA256:-$PINNED_RUNTIME_SHA256}"
RUNTIME="${APPIMAGE_RUNTIME:-$OUT_DIR/runtime-$ARCH}"

VERSION="$(tr -d '\r\n' < "$ROOT_DIR/resources/version.txt")"
printf '%s' "$VERSION" | grep -E '^[0-9]+\.[0-9]+\.[0-9]+$' >/dev/null || die "invalid version in resources/version.txt: '$VERSION'"
OUTPUT="KoggerApp-${VERSION}-${ARCH}.AppImage"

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
    platformthemes/libqxdgdesktopportal.so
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
    "$LOADER" libanl.so.1 libBrokenLocale.so.1 libcidn.so.1 libc.so.6 libdl.so.2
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

LIB_DIRS=("$QT_DIR/lib"
          "$SYSROOT/usr/lib/$TRIPLET"
          "$SYSROOT/lib/$TRIPLET"
          "$SYSROOT/usr/lib/$TRIPLET/pulseaudio"
          "$SYSROOT/usr/lib64"
          "$SYSROOT/usr/lib")

# ── Checks ──

for tool in "$READELF" patchelf mksquashfs sha256sum python3 curl; do
    command -v "$tool" >/dev/null || die "'$tool' not found"
done
[ "$(machine "$QT_DIR/lib/libQt6Core.so.6")" = "$(machine "$BIN")" ] \
    || die "$QT_DIR is not a $ARCH Qt kit (lib/libQt6Core.so.6 is '$(machine "$QT_DIR/lib/libQt6Core.so.6")')"
[ -x "$QT_HOST_DIR/libexec/qmlimportscanner" ] || die "no qmlimportscanner in $QT_HOST_DIR/libexec"
[ -d "$SYSROOT/usr/lib/$TRIPLET" ] || [ -d "$SYSROOT/usr/lib64" ] || die "'$KOGGER_SYSROOT' has no $ARCH libraries"
if [ -z "${STRIP:-}" ]; then
    for candidate in llvm-strip-18 llvm-strip; do
        if command -v "$candidate" >/dev/null; then STRIP="$candidate"; break; fi
    done
    [ -n "${STRIP:-}" ] || { [ "$ARCH" = "$(uname -m)" ] && STRIP=strip; } || die "no llvm-strip for a cross build; set STRIP"
fi

mkdir -p "$OUT_DIR"
if [ ! -f "$RUNTIME" ]; then
    echo "==> Downloading $RUNTIME_URL"
    curl -fL -o "$RUNTIME" "$RUNTIME_URL"
fi
echo "$RUNTIME_SHA256  $RUNTIME" | sha256sum -c --quiet - \
    || die "$RUNTIME does not match the pinned SHA-256; delete it to download again"

echo "==> $ARCH: $BIN, Qt $QT_DIR, system libraries from '${KOGGER_SYSROOT}'"

# ── AppDir: binary, qt.conf, desktop entry, icon ──

rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib" "$APPDIR/usr/plugins" "$APPDIR/usr/qml" \
         "$APPDIR/usr/share/applications" "$APPDIR/usr/share/icons/hicolor/512x512/apps"

cp "$BIN" "$APPDIR/usr/bin/KoggerApp"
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
    matches=("$QT_DIR"/plugins/$pattern)
    [ ${#matches[@]} -gt 0 ] || die "no plugin matches $pattern in $QT_DIR/plugins"
    for src in "${matches[@]}"; do
        rel="${src#"$QT_DIR"/plugins/}"
        mkdir -p "$APPDIR/usr/plugins/$(dirname "$rel")"
        cp "$src" "$APPDIR/usr/plugins/$rel"
    done
done
shopt -u nullglob

# ── QML modules ──

echo "==> QML modules"
"$QT_HOST_DIR/libexec/qmlimportscanner" -rootPath "$ROOT_DIR/qml" -exclude "$ROOT_DIR/qml/legacy_qml" \
    -importPath "$QT_DIR/qml" > "$OUT_DIR/qml-imports.json"
python3 - "$QT_DIR/qml" "$OUT_DIR/qml-imports.json" > "$OUT_DIR/qml-modules.txt" << 'EOF'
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
    find "$QT_DIR/qml/$rel" -maxdepth 1 -type f -exec cp -t "$APPDIR/usr/qml/$rel" {} +
done < "$OUT_DIR/qml-modules.txt"
echo "    $(wc -l < "$OUT_DIR/qml-modules.txt") modules"

# ── Shared libraries: NEEDED closure, system libraries left to the target ──

echo "==> Shared libraries"
declare -A SYSTEM=()
for lib in "${SYSTEM_LIBS[@]}"; do SYSTEM[$lib]=1; done
needed() { "$READELF" -d "$1" 2>/dev/null | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'; }
queue=("$APPDIR/usr/bin/KoggerApp")
while IFS= read -r -d '' f; do queue+=("$f"); done < <(find "$APPDIR/usr/plugins" "$APPDIR/usr/qml" -name '*.so*' -type f -print0)
missing=()
from_system=()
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
        [ "${src#"$QT_DIR"/}" != "$src" ] || from_system+=("$src")
    done
done
[ ${#missing[@]} -eq 0 ] || { printf 'ERROR: unresolved library: %s\n' "${missing[@]}" >&2; exit 1; }
echo "    $(find "$APPDIR/usr/lib" -type f | wc -l) libraries bundled, ${#from_system[@]} of them from the system"

# ── Copyright files of the system packages those libraries come from ──

package_of() {
    local path="$1" rel="${1#"$SYSROOT"}" list="" pkg=""
    if [ -z "$SYSROOT" ]; then
        pkg=$(dpkg -S "$path" 2>/dev/null | head -1 | cut -d: -f1 || true)
    else
        list=$(grep -lxF "$rel" "$SYSROOT"/var/lib/dpkg/info/*.list 2>/dev/null | head -1 || true)
        [ -z "$list" ] || { list="$(basename "$list" .list)"; pkg="${list%%:*}"; }
    fi
    [ -n "$pkg" ] || pkg=$(dpkg -S "*/$(basename "$path")" 2>/dev/null | head -1 | cut -d: -f1 || true)
    echo "$pkg"
}
command -v dpkg >/dev/null || die "'dpkg' not found (needed to find the package of each bundled system library)"
declare -A packages=()
unowned=()
for src in "${from_system[@]}"; do
    pkg="$(package_of "$src")"
    if [ -n "$pkg" ]; then packages[$pkg]=1; else unowned+=("$src"); fi
done
[ ${#unowned[@]} -eq 0 ] || { printf 'ERROR: no package owns %s\n' "${unowned[@]}" >&2; exit 1; }
no_copyright=()
for pkg in "${!packages[@]}"; do
    copyright="$SYSROOT/usr/share/doc/$pkg/copyright"
    if [ -f "$copyright" ]; then
        install -D -m 644 "$copyright" "$APPDIR/usr/share/doc/$pkg/copyright"
    else
        no_copyright+=("$copyright")
    fi
done
[ ${#no_copyright[@]} -eq 0 ] || { printf 'ERROR: missing %s\n' "${no_copyright[@]}" >&2; exit 1; }
echo "==> Copyright files of ${#packages[@]} packages in usr/share/doc"

ICU_LICENSE_MAJOR=73
if compgen -G "$APPDIR/usr/lib/libicuuc.so.*" >/dev/null; then
    [ -e "$APPDIR/usr/lib/libicuuc.so.$ICU_LICENSE_MAJOR" ] \
        || die "the Qt kit ships ICU $(cd "$APPDIR/usr/lib" && ls libicuuc.so.* | sed 's/libicuuc\.so\.//'), third_party/icu/LICENSE is ICU $ICU_LICENSE_MAJOR's; replace it and ICU_LICENSE_MAJOR"
    install -D -m 644 "$ROOT_DIR/third_party/icu/LICENSE" "$APPDIR/usr/share/doc/icu/LICENSE"
    echo "==> ICU $ICU_LICENSE_MAJOR license in usr/share/doc/icu"
fi

# ── Symbol tables ──

stripped=0
while IFS= read -r -d '' f; do
    if "$READELF" -S -W "$f" 2>/dev/null | grep ' \.symtab ' >/dev/null; then
        "$STRIP" --strip-all "$f"
        stripped=$((stripped + 1))
    fi
done < <(find "$APPDIR/usr" -type f \( -name KoggerApp -o -name '*.so*' \) -print0)
echo "==> Stripped $stripped ELF files that still had .symtab"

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
