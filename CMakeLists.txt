cmake_minimum_required(VERSION 3.22)

set(KOGGER_VERSION "0.0.0")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/version.txt")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/resources/version.txt" _kver LIMIT_COUNT 1)
    string(STRIP "${_kver}" _kver)
    if(_kver MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
        set(KOGGER_VERSION "${_kver}")
    endif()
endif()
string(REPLACE "." ";" _kvp "${KOGGER_VERSION}")
list(GET _kvp 0 _kvmaj)
list(GET _kvp 1 _kvmin)
list(GET _kvp 2 _kvpat)
math(EXPR KOGGER_VERSION_CODE "${_kvmaj} * 10000 + ${_kvmin} * 100 + ${_kvpat}")

project(KoggerApp VERSION ${KOGGER_VERSION} LANGUAGES CXX)

# Build revision, best effort: empty outside a git checkout
set(KOGGER_GIT_REVISION "")
find_package(Git QUIET)
if(GIT_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short=10 HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE KOGGER_GIT_REVISION
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/.git/HEAD")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" symbolic-ref -q --short HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE _kbranch
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
    if(_kbranch AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git/refs/heads/${_kbranch}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/.git/refs/heads/${_kbranch}")
    endif()
endif()

if(ANDROID)
    set(QT_ANDROID_ABIS "armeabi-v7a;arm64-v8a" CACHE STRING "Android target ABIs" FORCE)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)

# ── Compiler cache (ccache, when installed) ──
find_program(KOGGER_CCACHE ccache)
if(KOGGER_CCACHE)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${KOGGER_CCACHE}")
    message(STATUS "ccache: ${KOGGER_CCACHE}")
else()
    message(STATUS "ccache not found: compiler cache disabled")
endif()

# ── Clang on native x86_64 Linux: libstdc++ of the newest host GCC; cross builds take GCC from the sysroot ──
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
    file(GLOB _gcc_dirs LIST_DIRECTORIES true /usr/lib/gcc/x86_64-linux-gnu/*)
    list(SORT _gcc_dirs)
    list(REVERSE _gcc_dirs)
    if(_gcc_dirs)
        list(GET _gcc_dirs 0 _gcc_dir)
        if(IS_DIRECTORY "${_gcc_dir}")
            add_compile_options(--gcc-install-dir=${_gcc_dir})
        endif()
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS
    Core Gui Qml Quick QuickControls2 Network Sql Concurrent Positioning Svg Multimedia LinguistTools)

# ── Qt modules needed only at runtime by QML (presence check, not linked) ──
find_package(Qt6 REQUIRED COMPONENTS Core5Compat ShaderTools)

qt_standard_project_setup(REQUIRES 6.8)

set(CMAKE_AUTOUIC OFF)

option(KOGGER_FLASHER          "Build device flasher"                OFF)
option(KOGGER_SCENE_TESTING    "3D scene testing"                    OFF)
option(KOGGER_MANUAL_TESTING   "Manual testing hooks"                OFF)
option(KOGGER_ANDROID_OPENSSL  "Bundle OpenSSL into the Android APK" ON)

qt_add_executable(KoggerApp
    src/main.cpp
    src/settings_migration.h       src/settings_migration.cpp

    src/app_log.h                  src/app_log.cpp
    src/black_stripes_processor.h  src/black_stripes_processor.cpp
    src/console.h                  src/console.cpp
    src/console_list_model.h       src/console_list_model.cpp
    src/converter_xtf.h
    src/core.h                     src/core.cpp
    src/internet_manager.h         src/internet_manager.cpp
    src/dataset.h                  src/dataset.cpp
    src/dataset_defs.h
    src/data_interpolator.h        src/data_interpolator.cpp
    src/data_horizon.h             src/data_horizon.cpp
    src/dsp_defs.h
    src/epoch.h                    src/epoch.cpp
    src/hotkeys_manager.h          src/hotkeys_manager.cpp
    src/hotkeys_controller.h       src/hotkeys_controller.cpp
    src/id_binnary.h               src/id_binnary.cpp
    src/delaunay.h
    src/delaunay_defs.h
    src/logger.h                   src/logger.cpp
    src/map_defs.h                 src/map_defs.cpp
    src/isobaths_defs.h
    src/math_defs.h
    src/mav_link_conf.h
    src/proto_binnary.h
    src/stream_list.h              src/stream_list.cpp
    src/stream_list_model.h        src/stream_list_model.cpp
    src/themes.h
    src/language_controller.h
    src/ui_state_serializer.h      src/ui_state_serializer.cpp
    src/echogram_state_serializer.h src/echogram_state_serializer.cpp
    src/notifications.h            src/notifications.cpp
    src/firmware_upgrade_session.h src/firmware_upgrade_session.cpp
    src/input_device_tracker.h     src/input_device_tracker.cpp
    src/system_battery.h           src/system_battery.cpp
    src/xtf_conf.h
    src/location_reader.h          src/location_reader.cpp
    src/mosaic_index_provider.h    src/mosaic_index_provider.cpp
    src/app_utils.h
    src/ui_keepalive.h             src/ui_keepalive.cpp
    src/ui_probe.h                 src/ui_probe.cpp
)

target_compile_features(KoggerApp PRIVATE cxx_std_23)

configure_file(src/kogger_revision.cpp.in
    "${CMAKE_CURRENT_BINARY_DIR}/generated/kogger_revision.cpp" @ONLY)
target_sources(KoggerApp PRIVATE
    src/kogger_revision.h
    "${CMAKE_CURRENT_BINARY_DIR}/generated/kogger_revision.cpp")

target_include_directories(KoggerApp PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}/generated
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/freetype/include)

# C++ modules (each appends target_sources + include dirs to KoggerApp)
add_subdirectory(src/animation)
add_subdirectory(src/data_processor)
add_subdirectory(src/scene2d)
add_subdirectory(src/scene3d)
add_subdirectory(src/device)
add_subdirectory(src/autopilot)
add_subdirectory(src/link)
add_subdirectory(src/tile_engine)
add_subdirectory(src/video)
add_subdirectory(src/control)
add_subdirectory(src/mission)
add_subdirectory(src/tutorial)
add_subdirectory(src/gamepad)
add_subdirectory(src/helm)

# Optional build flags (off by default)
if(KOGGER_FLASHER)
    target_compile_definitions(KoggerApp PRIVATE FLASHER)
    target_sources(KoggerApp PRIVATE
        src/flasher/flasher.h        src/flasher/flasher.cpp
        src/flasher/deviceflasher.h  src/flasher/deviceflasher.cpp)
endif()
if(KOGGER_SCENE_TESTING)
    target_compile_definitions(KoggerApp PRIVATE SCENE_TESTING)
endif()
if(KOGGER_MANUAL_TESTING)
    target_compile_definitions(KoggerApp PRIVATE MANUAL_TESTING)
endif()

target_link_libraries(KoggerApp PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2
    Qt6::Network Qt6::Sql Qt6::Concurrent Qt6::Positioning Qt6::Svg Qt6::Multimedia)

target_sources(KoggerApp PRIVATE
    resources/icons.qrc
    resources/resources.qrc)

qt_add_resources(KoggerApp "kogger_main_qml"
    PREFIX "/"
    FILES qml/main.qml)

# ── QML modules (one CMakeLists per dir, STATIC; RESOURCE_PREFIX /qml → :/qml/<uri>/) ──
add_subdirectory(qml/kqml_types)
add_subdirectory(qml/controls)
add_subdirectory(qml/menus)
add_subdirectory(qml/settings)
add_subdirectory(qml/devices)
add_subdirectory(qml/scene2d)
add_subdirectory(qml/scene3d)
add_subdirectory(qml/app)

target_link_libraries(KoggerApp PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,kogger_kqml_types,kogger_controls,kogger_menus,kogger_settings,kogger_devices,kogger_scene2d,kogger_scene3d,kogger_app>")

set_target_properties(KoggerApp PROPERTIES AUTOGEN_ORIGIN_DEPENDS OFF)

if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.1)
    set_property(TARGET KoggerApp PROPERTY AUTOMOC_INCLUDE_DIRECTORIES
        "$<TARGET_PROPERTY:KoggerApp,INCLUDE_DIRECTORIES>")
endif()

get_target_property(_kogger_qtcore_type Qt6::Core TYPE)
if(_kogger_qtcore_type STREQUAL "SHARED_LIBRARY")
    set_target_properties(KoggerApp PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
endif()

if(KOGGER_CCACHE)
    add_custom_command(TARGET KoggerApp POST_BUILD
        COMMAND "${KOGGER_CCACHE}" --show-stats
        COMMAND "${KOGGER_CCACHE}" --zero-stats
        VERBATIM)
endif()

qt_add_translations(KoggerApp
    TS_FILES
        translations/translation_en.ts
        translations/translation_ru.ts
        translations/translation_pl.ts
    RESOURCE_PREFIX "/translations")

# ── Desktop-only sources ─────────────────────────────────────────────────
if(NOT ANDROID)
    target_sources(KoggerApp PRIVATE
        src/instance_lock.h            src/instance_lock.cpp)
endif()

# ── Platform branches ────────────────────────────────────────────────────
if(ANDROID)
    find_package(Qt6 REQUIRED COMPONENTS SerialPort)
    list(APPEND QT_ANDROID_MULTI_ABI_FORWARD_VARS KOGGER_ANDROID_OPENSSL)
    set_target_properties(KoggerApp PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_SOURCE_DIR}/platform/android
        QT_ANDROID_VERSION_NAME "${KOGGER_VERSION}"
        QT_ANDROID_VERSION_CODE "${KOGGER_VERSION_CODE}")
    target_link_options(KoggerApp PRIVATE $<$<CONFIG:Release>:-s>)
    target_include_directories(KoggerApp PRIVATE ${CMAKE_SOURCE_DIR})
    target_link_libraries(KoggerApp PRIVATE
        "${CMAKE_SOURCE_DIR}/third_party/freetype/lib/${CMAKE_ANDROID_ARCH_ABI}/libfreetype.a"
        z)
    target_sources(KoggerApp PRIVATE platform/android/shaders.qrc)

    # ── Qt plugins packaged into the APK ──
    function(kogger_android_plugins type)
        set(plugins "")
        foreach(plugin IN LISTS ARGN)
            if(NOT TARGET Qt6::${plugin})
                message(FATAL_ERROR "Qt plugin Qt6::${plugin} (${type}) is not known to this Qt installation")
            endif()
            list(APPEND plugins Qt6::${plugin})
        endforeach()
        qt_import_plugins(KoggerApp INCLUDE_BY_TYPE ${type} ${plugins})
    endfunction()
    kogger_android_plugins(platforms          QAndroidIntegrationPlugin)
    kogger_android_plugins(imageformats       QSvgPlugin QJpegPlugin)
    kogger_android_plugins(iconengines        QSvgIconPlugin)
    kogger_android_plugins(multimedia         QFFmpegMediaPlugin QAndroidMediaPlugin)
    kogger_android_plugins(networkinformation QAndroidNetworkInformationPlugin)
    kogger_android_plugins(position
        QGeoPositionInfoSourceFactoryAndroidPlugin
        QGeoPositionInfoSourceFactoryNmeaPlugin
        QGeoPositionInfoSourceFactoryPollPlugin)
    kogger_android_plugins(sqldrivers         QSQLiteDriverPlugin)
    kogger_android_plugins(tls                QTlsBackendOpenSSLPlugin)
    qt_import_plugins(KoggerApp EXCLUDE_BY_TYPE platforminputcontexts)
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        qt_import_plugins(KoggerApp EXCLUDE Qt6::QQuick3DProfilerAdapterFactoryPlugin)
    else()
        qt_import_plugins(KoggerApp EXCLUDE_BY_TYPE qmltooling)
    endif()

    if(NOT ANDROID_SDK_ROOT)
        set(ANDROID_SDK_ROOT "$ENV{ANDROID_SDK_ROOT}")
    endif()
    if(KOGGER_ANDROID_OPENSSL)
        set(_kogger_openssl_cmake "${ANDROID_SDK_ROOT}/android_openssl/android_openssl.cmake")
        if(NOT EXISTS "${_kogger_openssl_cmake}")
            message(FATAL_ERROR
                "OpenSSL for Android not found: ${_kogger_openssl_cmake}\n"
                "(ANDROID_SDK_ROOT = '${ANDROID_SDK_ROOT}')\n"
                "Without it the APK has no libssl/libcrypto and HTTPS/TLS does not work.\n"
                "Install it:\n"
                "  git clone https://github.com/KDAB/android_openssl.git \"${ANDROID_SDK_ROOT}/android_openssl\"\n"
                "or configure with -DKOGGER_ANDROID_OPENSSL=OFF to build without OpenSSL.")
        endif()
        include("${_kogger_openssl_cmake}")
        add_android_openssl_libraries(KoggerApp)
    else()
        message(WARNING "KOGGER_ANDROID_OPENSSL is OFF: the APK has no OpenSSL, HTTPS/TLS will not work")
    endif()
    add_subdirectory(platform/android/src)
elseif(WIN32)
    set_target_properties(KoggerApp PROPERTIES WIN32_EXECUTABLE ON)
    # ── Release: CodeView debug info into KoggerApp.pdb next to the exe, no COFF symbol table in the exe ──
    target_compile_options(KoggerApp PRIVATE "$<$<CONFIG:Release>:-g;-gcodeview>")
    target_link_options(KoggerApp PRIVATE "$<$<CONFIG:Release>:-Wl,--pdb=;-Wl,-Xlink=-pdbaltpath:KoggerApp.pdb>")
    find_package(Qt6 REQUIRED COMPONENTS Widgets SerialPort)
    target_link_libraries(KoggerApp PRIVATE Qt6::Widgets Qt6::SerialPort opengl32
        "${CMAKE_SOURCE_DIR}/third_party/freetype/lib/llvm-mingw-x64/libfreetype.a")
    target_sources(KoggerApp PRIVATE resources/shaders.qrc resources/file.rc)
elseif(UNIX)
    find_package(Qt6 REQUIRED COMPONENTS Widgets SerialPort)
    target_link_libraries(KoggerApp PRIVATE Qt6::Widgets Qt6::SerialPort)
    target_link_options(KoggerApp PRIVATE $<$<CONFIG:Release>:-s>)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm")
        target_compile_definitions(KoggerApp PRIVATE LINUX_ES)
        # ── GLES only: --as-needed drops libGLX/libOpenGL that Qt6::Gui adds through OpenGL::GL; x86_64 renders with desktop GL ──
        target_link_options(KoggerApp PRIVATE "LINKER:--as-needed")
        target_link_libraries(KoggerApp PRIVATE GLESv2 png brotlidec z
            "${CMAKE_SOURCE_DIR}/third_party/freetype/lib/linux-aarch64/libfreetype.a")
        target_sources(KoggerApp PRIVATE platform/android/shaders.qrc)
    else()
        target_compile_definitions(KoggerApp PRIVATE LINUX_DESKTOP)
        target_link_libraries(KoggerApp PRIVATE GL
            "${CMAKE_SOURCE_DIR}/third_party/freetype/lib/linux-x86_64/libfreetype.a")
        target_sources(KoggerApp PRIVATE resources/shaders.qrc)
    endif()
endif()

# ── SDL3 game controllers (optional per kit) ──
set(KOGGER_SDL3_DIR "${CMAKE_SOURCE_DIR}/third_party/sdl3")
if(ANDROID)
    set(KOGGER_SDL3_LIB "${KOGGER_SDL3_DIR}/lib/${CMAKE_ANDROID_ARCH_ABI}/libSDL3.so")
elseif(WIN32)
    set(KOGGER_SDL3_LIB "${KOGGER_SDL3_DIR}/lib/llvm-mingw-x64/libSDL3.a")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm")
    set(KOGGER_SDL3_LIB "${KOGGER_SDL3_DIR}/lib/linux-aarch64/libSDL3.a")
else()
    set(KOGGER_SDL3_LIB "${KOGGER_SDL3_DIR}/lib/linux-x86_64/libSDL3.a")
endif()
if(EXISTS "${KOGGER_SDL3_LIB}")
    target_compile_definitions(KoggerApp PRIVATE KOGGER_SDL3 SDL_MAIN_HANDLED)
    target_include_directories(KoggerApp PRIVATE "${KOGGER_SDL3_DIR}/include")
    target_link_libraries(KoggerApp PRIVATE "${KOGGER_SDL3_LIB}")
    if(ANDROID)
        foreach(abi IN LISTS QT_ANDROID_ABIS)
            if(EXISTS "${KOGGER_SDL3_DIR}/lib/${abi}/libSDL3.so")
                set_property(TARGET KoggerApp APPEND PROPERTY QT_ANDROID_EXTRA_LIBS
                    "${KOGGER_SDL3_DIR}/lib/${abi}/libSDL3.so")
            endif()
        endforeach()
    elseif(WIN32)
        target_link_libraries(KoggerApp PRIVATE
            setupapi winmm imm32 version ole32 oleaut32 uuid advapi32 shell32 user32 gdi32 kernel32)
    else()
        target_link_libraries(KoggerApp PRIVATE dl pthread m)
    endif()
else()
    message(STATUS "SDL3 not found (${KOGGER_SDL3_LIB}): gamepad support disabled")
endif()
