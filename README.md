<p align="center">
  <a href="https://kogger.tech/koggerapp/">
    <img src="resources/images/readme_md/kogger_app_logo.png" alt="KoggerApp Logo" width="670">
  </a>
</p>

<p align="center">
    <a href="https://github.com/koggertech/KoggerApp/releases" style="text-decoration:none;">
      <img src="https://img.shields.io/github/v/release/koggertech/KoggerApp?label=release&color=blue" alt="Latest Release">
    </a>
</p>

*KoggerApp* is a full-featured, easy-to-use, and free open-source software (FOSS) solution designed for hydrographic and survey applications. Whether you're a beginner or an experienced professional, KoggerApp delivers highly detailed visualization of sonar data collected from Kogger devices. The application is cross-platform and available for Windows, Android, and Linux.

---

### 🚤 *Key Features*
- Multiple connections of Kogger sonars via serial port or TCP/UDP network.

- Info panel with sonar, navigation and autopilot telemetry (depth, position, battery level, speed, communication quality).

- Real-time display of highly detailed echogram.
<p align="center">
<img src="resources/webp/readme_md/echogram.webp" alt="Echogram" width="768">
<img src="resources/images/readme_md/echogram.jpg" alt="Echogram_screen" width="768">
</p>

- Depth calculation from received sonar data.

- Manual editing of measurement data (depth, bottom surface, etc.).

- Real-time isobaths calculation.
<p align="center">
<img src="resources/webp/readme_md/isobaths.webp" alt="Isobaths_preview" width="768">
<img src="resources/images/readme_md/isobaths.jpg" alt="Isobaths_screen" width="768">
</p>

- Real-time calculation of side scan mosaics.
<p align="center">
<img src="resources/webp/readme_md/echogram_and_mosaic.webp" alt="Echogram_and_Mosaic_preview" width="768">
<img src="resources/images/readme_md/mosaic.jpg" alt="Mosaic_preview" width="768">
<img src="resources/images/readme_md/mosaic_2.jpg" alt="Mosaic_preview_2" width="768">
</p>

- Loading and displaying a globe map for georeferencing measurements to the survey location.

- Convert bottom track, bottom surface to .csv file for importing measurements into other applications.

- Customization of sonar acquisition parameters (frequency, sound speed, resolution, etc.).
<p align="center">
<img src="resources/images/readme_md/sonar_settings.jpg" alt="Sonar settings" width="768">
</p>

- Switching modes of operation for new users and professional researchers.

---

### 🛠️ *Installation*
You can download the latest release from the [Releases page](https://github.com/koggertech/KoggerApp/releases).

🪟 Windows (x86_64):  
Supported versions: Windows 10 (1809 or later), 11.  
- Portable: Download .zip. Extract and run "KoggerApp.exe".  
- Installer: Download and launch the installer (Optionally associates .klf files with the app during setup).

🤖 Android (universal APK: armeabi-v7a + arm64-v8a):  
Supported versions: Android 9.0 (Pie, level 28) and above.  
A single **universal .apk** carries both ABIs, so there is no per-device variant to choose — download that one file and install it. You may need to enable "Install from unknown sources" in your device settings.

🐧 Linux (x86_64 and aarch64, AppImage):  
The AppImage bundles Qt and the application's own libraries — it runs on any modern distribution with **glibc 2.39 or newer**. Both AppImages are built against Ubuntu 24.04, and glibc is never bundled into an AppImage; check yours with `ldd --version`. The GPU driver, X11/Wayland client libraries, fonts and audio come from the system. The app runs in an X11 or a Wayland session; without a desktop (kiosk, framebuffer) start it with `QT_QPA_PLATFORM=eglfs`.

Runs on: Ubuntu 24.04+, Linux Mint 22+, Pop!_OS 24.04+, elementary OS 8+, Debian 13+, Fedora 40+, RHEL / Rocky / AlmaLinux 10+, Arch / Manjaro / EndeavourOS and openSUSE Tumbleweed; aarch64 also Raspberry Pi OS based on Debian 13 (bookworm-based images have glibc 2.36 and do not run it).

Download the .AppImage file for your architecture and make it executable:
```bash
chmod +x KoggerApp_version_linux_x86_64.AppImage
```
and run:
```bash
./KoggerApp_version_linux_x86_64.AppImage
```

---

### 🧱 *Build Instructions*
*KoggerApp* is a cross-platform C++ Qt QML project, built with **CMake** (CMake ≥ 3.22, 4.1+ recommended, Qt 6.8.3, C++23). You can build it on Windows, Linux, and Android using the appropriate Qt kits and compilers. The easiest way is to open the top-level `CMakeLists.txt` in Qt Creator, select a kit, and build; a command-line example is given for Linux below.

📦 Required Qt modules  
Besides the base Qt 6.8.3 kit, every platform (Windows, Linux, both Android ABIs) needs these add-on modules. CMake configure stops with an error when one of them is missing.

| Module | Maintenance Tool / aqtinstall name | Used for |
|---|---|---|
| Qt Multimedia | `qtmultimedia` | video |
| Qt Positioning | `qtpositioning` | location |
| Qt Serial Port | `qtserialport` | serial links (on Android only its headers are used; the serial code there is built in) |
| Qt 5 Compatibility Module | `qt5compat` | `Qt5Compat.GraphicalEffects` in QML |
| Qt Shader Tools | `qtshadertools` | loaded at runtime by `Qt5Compat.GraphicalEffects` |

Installing with aqtinstall (`pip install aqtinstall`):
```bash
MODULES="qtmultimedia qtpositioning qtserialport qt5compat qtshadertools"
# Windows, LLVM-MinGW
aqt install-qt windows desktop 6.8.3 win64_llvm_mingw -m $MODULES
# Linux
aqt install-qt linux desktop 6.8.3 linux_gcc_64 -m $MODULES
# Android: both ABIs of the universal APK
aqt install-qt all_os android 6.8.3 android_arm64_v8a -m $MODULES
aqt install-qt all_os android 6.8.3 android_armv7 -m $MODULES
```

🪟 Windows (x86_64):  
Compiler: LLVM-MinGW 17.0.6  
Qt version: Qt 6.8.3 (llvm-mingw_64)  
Steps:
- Open `CMakeLists.txt` in Qt Creator (File > Open File or Project)
- Select the LLVM-MinGW 64-bit kit
- Build > Build Project (Qt Creator runs CMake configure automatically)
- Run from Qt Creator or find `KoggerApp.exe` under `build/`

🤖 Android (armeabi-v7a, arm64-v8a)  
Compiler: Clang from NDK 27.3.13750724  
Qt version: Qt 6.8.3 (android_arm64_v8a)  
Set up the Android SDK/NDK in Qt Creator (Tools > Options > Devices > Android)  
Requirements besides the SDK/NDK:
- Qt for Android for **both** ABIs, `android_arm64_v8a` and `android_armv7`, each with the modules listed above. The desktop Qt used as the Android host (`QT_HOST_PATH`) needs `qtshadertools` too, otherwise configure fails on `Qt6ShaderToolsTools`.
- OpenSSL for Android (HTTPS/TLS, e.g. map tiles), the same package Qt Creator's Android settings download:  
  `git clone https://github.com/KDAB/android_openssl.git "$ANDROID_SDK_ROOT/android_openssl"`  
  Configure stops when `$ANDROID_SDK_ROOT/android_openssl/android_openssl.cmake` is missing. `-DKOGGER_ANDROID_OPENSSL=OFF` builds the APK without OpenSSL on purpose: HTTPS/TLS will not work in it.
- JDK 17–23 (17 or 21 recommended): Android Gradle Plugin 8.6 needs JDK 17 or newer, and the project's Gradle 8.10 does not run on JDK 24 or newer.

Steps:
- Open `CMakeLists.txt` in Qt Creator
- Select the Android (arm64-v8a) kit — a single kit produces a **universal APK** with both ABIs; keep the `android_armv7` Qt installation present for the second-ABI sub-build
- Build > Build Project
- Install the generated `.apk` on a device

Qt plugins in the APK are listed explicitly in the Android branch of `CMakeLists.txt`, so the APK contents do not depend on which extra Qt modules are installed on the build machine:

| Plugin type | Packaged | Used for |
|---|---|---|
| `platforms` | `QAndroidIntegrationPlugin` | Android platform |
| `imageformats` | `QSvgPlugin`, `QJpegPlugin` | SVG icons, JPEG map tiles (PNG support is built into Qt) |
| `iconengines` | `QSvgIconPlugin` | SVG icon engine |
| `multimedia` | `QFFmpegMediaPlugin`, `QAndroidMediaPlugin` | video output |
| `networkinformation` | `QAndroidNetworkInformationPlugin` | online/metered status |
| `position` | Android, NMEA and poll position sources | device location |
| `sqldrivers` | `QSQLiteDriverPlugin` | tile cache, mosaic database |
| `tls` | `QTlsBackendOpenSSLPlugin` | HTTPS |
| `platforminputcontexts` | none | the Android keyboard is handled by the platform plugin |
| `qmltooling` | none; Debug builds keep the QML debugging plugins | QML debugging |

To add a plugin, put its `Qt6::` target name without the prefix on the matching `kogger_android_plugins(<type> ...)` line, or add a line for a new type; configure stops if the Qt installation does not know the name. After changing the list, delete `android-build-KoggerApp/` in the build directory before building: `androiddeployqt` never removes libraries left there by an earlier build.

🐧 Linux (x86_64)  
Compiler: Clang 18.1.3  
Qt version: Qt 6.8.3 (gcc_64)  

Build dependencies besides Qt itself:
- Debian / Ubuntu: `sudo apt install build-essential cmake ninja-build libgl1-mesa-dev libpulse0`
- Fedora / RHEL: `sudo dnf install gcc-c++ cmake ninja-build mesa-libGL-devel`
- Arch / Manjaro: `sudo pacman -S base-devel cmake ninja mesa`
- openSUSE: `sudo zypper install gcc-c++ cmake ninja Mesa-libGL-devel`

Clone and build (set `CMAKE_PREFIX_PATH` to your Qt installation):
```bash
git clone https://github.com/koggertech/KoggerApp.git
cd KoggerApp
cmake -S . -B build -G Ninja \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/gcc_64"
cmake --build build -j"$(nproc)"
./build/KoggerApp
```

🐧 Linux (aarch64)  
Compiler: Clang 18.1.3  
Qt version: Qt 6.8.3 (gcc_arm64)  

On aarch64 the app renders with OpenGL ES 2 instead of desktop OpenGL and links `GLESv2`, `png`
and `brotlidec`; the aarch64 FreeType archive also needs zlib. Besides the Linux packages above,
install (Debian / Ubuntu names) `libgles-dev libpng-dev libbrotli-dev zlib1g-dev`.

📦 AppImage (x86_64 and aarch64)  
`scripts/linux_deploy_release.sh` packs a Release build into
`out_x64/KoggerApp-<version>-x86_64.AppImage` (or `out_aarch64/KoggerApp-<version>-aarch64.AppImage`).
The architecture and the Qt kit are taken from the binary itself.
```bash
sudo apt install patchelf squashfs-tools python3 curl
scripts/linux_deploy_release.sh
```
- By default it packs `build/Desktop_Qt_6_8_3-Release` — Qt Creator's Release directory for the
  "Desktop Qt 6.8.3" kit. Another build directory: `BUILD_DIR=<dir> scripts/linux_deploy_release.sh`.
- The first run downloads the AppImage runtime (pinned by SHA-256) into the output folder and
  reuses it afterwards.
- A cross build also needs `QT_HOST_DIR` (the host Qt, for `qmlimportscanner`) and
  `KOGGER_SYSROOT` (the target sysroot the binary was linked against).

⚡ Faster rebuilds (optional)  
If [ccache](https://ccache.dev) is installed, CMake picks it up automatically and objects whose sources did not change (after switching branches, `git reset`, a clean rebuild) are taken from the cache instead of being recompiled. Without it the build works as before.
- Windows: `choco install ccache` (as administrator), then restart Qt Creator so it sees the new `PATH`
- Linux: `sudo apt install ccache` / `sudo dnf install ccache` / `sudo pacman -S ccache` / `sudo zypper install ccache`
- Re-run CMake once: the configure output says `ccache: <path>`, and every build that relinks the app prints the ccache hit/miss statistics for that build at the end of the compile output

---

### 💻 *Get Involved!*
KoggerApp is open-source, meaning you have the power to shape it! Whether you're fixing bugs, adding features, or customizing for your specific needs, KoggerApp welcomes contributions from the community.

---

### 📜 *License*
KoggerApp is released under the **GNU General Public License v3** — full text in [LICENSE](LICENSE).

Third-party components: [Qt](https://www.qt.io/) 6.8.3 (GNU LGPL v3), [FFmpeg](https://ffmpeg.org/) 7.1 (GNU LGPL v2.1 or later), [FreeType](https://freetype.org/) 2.13.2 (FreeType License). Provenance and sources: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). All license texts also ship in the app — *Settings → Interface → About*.

---

### 🔗 *Useful links*
- 🌐 [Official Website](https://kogger.tech/)
- 📄 [KoggerApp Product Page](https://kogger.tech/koggerapp/)
- 📄 [KoggerApp - first introductory post](https://kogger.tech/koggerapp-sonar-survey-software/)
- 📄 [KoggerApp - second introductory post](https://kogger.tech/koggerapp-sonar-survey-workflow/)

---

Unlock next-level insights in hydrography and survey with KoggerApp.

<p align="center">
<a href="https://kogger.tech/">
  <img src="resources/images/readme_md/kogger_logo.png" alt="kogger logo" width="670">
</a>
</p>
