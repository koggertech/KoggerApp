# ICU license text

## Origin

    https://github.com/unicode-org/icu/blob/release-73-2/icu4c/LICENSE
    git blob 22472dc2ec219cd7d4d97a66e9a3cce6e2a4acc1, sha256 f3005e195ff74d8812cc1f182a1c446fab678d70a10e3dada497585befee5416

`LICENSE` is that file, byte-identical. No ICU code or binary is vendored here.

## Why it is here

The Qt 6.8.3 Linux kits (`gcc_64`, `gcc_arm64`) ship ICU 73.2 (`libicuuc.so.73`,
`libicui18n.so.73`, `libicudata.so.73`); `libQt6Core.so.6` needs them, so the Linux AppImage
bundles them. The kits carry no ICU license text, and ICU is not a package of the system the
AppImage is built on, so `scripts/linux_deploy_release.sh` copies this file into the AppImage as
`usr/share/doc/icu/LICENSE`. The script stops if the bundled ICU is not 73: after a Qt update,
replace `LICENSE` with the matching ICU release's file and update the major version in the script.

## License

ICU is under the Unicode license (`UNICODE, INC. LICENSE AGREEMENT - DATA FILES AND SOFTWARE`); the
file also carries the notices of the third-party code ICU includes.
