# FreeType

## Origin

    https://downloads.sourceforge.net/project/freetype/freetype2/2.13.2/freetype-2.13.2.tar.xz

Version **2.13.2**, confirmed two ways in this tree: `include/freetype/freetype.h` declares
`FREETYPE_MAJOR 2` / `FREETYPE_MINOR 13` / `FREETYPE_PATCH 2`, and the Android archives
(`lib/arm64-v8a`, `lib/armeabi-v7a`) carry the string `2.13.2`. The other three archives are
stripped and hold no version string.

`include/` holds the public headers. `lib/<kit>/libfreetype.a` holds **prebuilt static**
archives, one per kit: `arm64-v8a`, `armeabi-v7a` (Android ABIs), `linux-aarch64`, `linux-x86_64`
(Linux; the compiler does not matter for a C archive, the build host's glibc does) and
`llvm-mingw-x64` (Windows; the toolchain matters there — llvm-mingw links against UCRT, unlike
MinGW-GCC or MSVC builds). No FreeType source code is vendored.

No archive checksum is recorded: what is vendored here are prebuilt libraries, not a copy of
the release tarball, so there is nothing in the tree to hash against upstream.

## Linux archives: external dependencies

What each Linux archive needs from the system, read from the archive itself
(`nm -u` minus the symbols it defines, `readelf -p .comment`, `readelf -r`):

| | `linux-aarch64` | `linux-x86_64` |
|---|---|---|
| Built by | GCC 11.4.0 (Ubuntu 22.04), FreeType's own `configure` | GCC 10.3.1 (ALT Sisyphus), FreeType's CMake |
| Code model | PIC (GOT relocations) — links into a PIE | PIC (`_GLOBAL_OFFSET_TABLE_`) |
| libpng | **yes** — `png_*`, from `sfnt.o` (PNG glyphs) | no |
| Brotli | **yes** — `BrotliDecoderDecompress`, from `sfnt.o` (WOFF2) | no |
| zlib | **yes** — `inflate`, `inflateInit2_`, `inflateEnd`, `inflateReset`, from `ftgzip.o` | no — FreeType's bundled zlib copy, all its symbols local |
| bzip2 | no — `FT_Stream_OpenBzip2` is the disabled stub | no — same stub |
| HarfBuzz | no | no |
| glibc | only symbols old glibc already has; no `__isoc23_*`, no `strlcpy`/`strlcat` | same |

So the aarch64 branch of `CMakeLists.txt` links `png brotlidec z` next to the archive — without
`z` lld stops on `inflate*` from `ftgzip.o`, since it does not pull libraries in through other
libraries' dependencies — and the x86_64 app links nothing but libc for FreeType. Neither archive raises the glibc floor: the app's glibc
requirement comes from the system it is linked on (glibc 2.39 for Ubuntu 24.04), not from
FreeType. Linux aarch64 build packages: `libpng-dev libbrotli-dev zlib1g-dev` (with `libgles-dev`
for the GLES renderer).

⚠️ FreeType is linked **statically**, so it ends up inside the shipped binary — unlike Qt and
FFmpeg, which are dynamic. It is the one dependency whose code is distributed as part of
`KoggerApp` itself.

## License

FreeType is dual-licensed: the **FreeType License** (`FTL.TXT`, a BSD-style licence with an
advertising/attribution clause) or **GPL v2**. This project takes it under the **FTL**.

`FTL.TXT` in this directory is a verbatim copy of the same licence text Qt ships at
`Src/qtbase/LICENSES/FTL.txt` (Qt bundles FreeType too); the two files are byte-identical.

The FTL asks that FreeType be credited in the documentation of any product that uses it. That
credit lives in [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md) and in the app's
**About** page, which renders `FTL.TXT` from the resource bundle.
