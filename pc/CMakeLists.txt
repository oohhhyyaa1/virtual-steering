cmake_minimum_required(VERSION 3.24)
project(VirtualSteering LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT so the .exe runs without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT WIN32)
    # Linux: terminal app + uinput virtual controller (no window, no driver). Windows-only parts are left out:
    # Studio UI, ViGEm, keyboard output, Bluetooth, game profiles, AC / SCS shared-memory telemetry.
    find_package(Threads REQUIRED)
    add_executable(virtual-steering
        src/linux/main.cpp
        src/linux/UinputPad.cpp
        src/linux/AdbLinux.cpp
        src/linux/ScreenshotLinux.cpp
        src/InputState.cpp
        src/net/Net.cpp
        src/net/UdpServer.cpp
        src/net/TcpServer.cpp
        src/net/Discovery.cpp
        src/net/Session.cpp src/net/OpenTrack.cpp src/net/Devices.cpp src/net/Cockpit.cpp
        src/net/Crypto.cpp
        src/net/Trust.cpp
        src/telemetry/Telemetry.cpp src/telemetry/Recorder.cpp src/telemetry/IRacing.cpp src/telemetry/SimConnectFlight.cpp
        src/feedback/ForceFeedback.cpp)
    target_include_directories(virtual-steering PRIVATE src)
    target_link_libraries(virtual-steering PRIVATE Threads::Threads)
    target_compile_options(virtual-steering PRIVATE -Wall -Wextra -Wno-unused-parameter)
    # Bluetooth through BlueZ needs sd-bus (libsystemd-dev). Without it the app builds with Wi-Fi and USB only.
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(SYSTEMD QUIET IMPORTED_TARGET libsystemd)
    endif()
    if(SYSTEMD_FOUND)
        target_sources(virtual-steering PRIVATE src/linux/BtLinux.cpp)
        target_compile_definitions(virtual-steering PRIVATE VS_HAVE_BLUEZ)
        target_link_libraries(virtual-steering PRIVATE PkgConfig::SYSTEMD)
        message(STATUS "Bluetooth: on (BlueZ via libsystemd ${SYSTEMD_VERSION})")
    else()
        message(STATUS "Bluetooth: off (install libsystemd-dev and pkg-config to enable it)")
    endif()

    add_executable(protocol_test tools/protocol_test.cpp src/InputState.cpp src/net/Session.cpp src/net/OpenTrack.cpp src/net/Devices.cpp src/net/Cockpit.cpp src/net/Crypto.cpp src/net/Trust.cpp src/telemetry/Telemetry.cpp src/telemetry/Recorder.cpp src/telemetry/IRacing.cpp src/telemetry/SimConnectFlight.cpp src/feedback/ForceFeedback.cpp)
    target_include_directories(protocol_test PRIVATE src)
    target_compile_definitions(protocol_test PRIVATE VS_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/../protocol/vectors.txt")
    target_link_libraries(protocol_test PRIVATE Threads::Threads)

    add_executable(perf_bench tools/perf_bench.cpp src/InputState.cpp src/net/Session.cpp src/net/OpenTrack.cpp src/net/Devices.cpp src/net/Cockpit.cpp src/net/Crypto.cpp src/net/Trust.cpp src/telemetry/Telemetry.cpp src/telemetry/Recorder.cpp src/telemetry/IRacing.cpp src/telemetry/SimConnectFlight.cpp src/feedback/ForceFeedback.cpp)
    target_include_directories(perf_bench PRIVATE src)
    target_link_libraries(perf_bench PRIVATE Threads::Threads)

    add_executable(recorder_test tools/recorder_test.cpp src/telemetry/Recorder.cpp)
    target_include_directories(recorder_test PRIVATE src)
    target_link_libraries(recorder_test PRIVATE Threads::Threads)

    add_executable(irsdk_test tools/irsdk_test.cpp src/telemetry/IRacing.cpp)
    add_executable(simconnect_test tools/simconnect_test.cpp src/telemetry/SimConnectFlight.cpp)
    target_include_directories(simconnect_test PRIVATE src)
    target_include_directories(irsdk_test PRIVATE src)

    add_executable(mouse_test tools/mouse_test.cpp src/MouseOut.cpp)
    target_include_directories(mouse_test PRIVATE src)

    add_executable(analyzer_test tools/analyzer_test.cpp src/analysis/Analyzer.cpp src/telemetry/Recorder.cpp)
    target_include_directories(analyzer_test PRIVATE src)
    target_link_libraries(analyzer_test PRIVATE Threads::Threads)

    add_executable(session_tool tools/session_tool.cpp src/telemetry/Recorder.cpp)
    target_include_directories(session_tool PRIVATE src)
    target_link_libraries(session_tool PRIVATE Threads::Threads)

    add_executable(linux_pad_test tools/linux_pad_test.cpp)
    target_include_directories(linux_pad_test PRIVATE src)

    install(TARGETS virtual-steering RUNTIME DESTINATION bin)

    # Virtual Steering Studio: the same window as on Windows, on GLFW + OpenGL. Needs libglfw3-dev; without it only
    # the terminal app is built.
    find_package(glfw3 QUIET)
    find_package(OpenGL QUIET)
    if(NOT glfw3_FOUND OR NOT OpenGL_FOUND)
        message(STATUS "Studio window: off (install libglfw3-dev and libgl-dev to enable it)")
        return()
    endif()
    include(FetchContent)
    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG v1.91.9
        GIT_SHALLOW TRUE
        SOURCE_SUBDIR _none)
    FetchContent_Declare(json
        URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR _none)
    FetchContent_MakeAvailable(imgui json)
    get_target_property(VS_SOURCES virtual-steering SOURCES)
    list(REMOVE_ITEM VS_SOURCES src/linux/main.cpp)
    add_executable(virtual-steering-studio ${VS_SOURCES}
        src/linux/studio_main.cpp
        src/linux/KeyboardLinux.cpp
        src/linux/MouseLinux.cpp
        src/MouseOut.cpp
        src/Keyboard.cpp
        src/Platform.cpp
        src/Update.cpp
        src/profiles/Profiles.cpp
        src/studio/Studio.cpp
        src/analysis/Analyzer.cpp
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
    target_include_directories(virtual-steering-studio PRIVATE src ${json_SOURCE_DIR}/include ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    target_link_libraries(virtual-steering-studio PRIVATE Threads::Threads glfw OpenGL::GL ${CMAKE_DL_LIBS})
    if(SYSTEMD_FOUND)
        target_compile_definitions(virtual-steering-studio PRIVATE VS_HAVE_BLUEZ)
        target_link_libraries(virtual-steering-studio PRIVATE PkgConfig::SYSTEMD)
    endif()
    install(TARGETS virtual-steering-studio RUNTIME DESTINATION bin)
    message(STATUS "Studio window: on (GLFW ${glfw3_VERSION})")
    return()
endif()

include(FetchContent)
# Third-party sources only; we compile them ourselves (SOURCE_SUBDIR points nowhere so their CMake is skipped).
FetchContent_Declare(vigemclient
    GIT_REPOSITORY https://github.com/nefarius/ViGEmClient.git
    GIT_TAG b66d02d57e32cc8595369c53418b843e958649b4   # pinned: 'master' could change under a release build
    GIT_SHALLOW FALSE
    SOURCE_SUBDIR _none)
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR _none)
# JSON for profiles: header-only release tarball (~100 KB), no git history.
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR _none)
# SCS Telemetry SDK headers (MIT-style licence, ~60 KB zip) for the ETS2 / ATS plugin.
FetchContent_Declare(scssdk
    URL https://download.eurotrucksimulator2.com/scs_sdk_1_14.zip
    URL_HASH SHA256=c6c1f7376b7324994d9f9c567f3c4141fbbf305b6bf803bc4cfeef2437b2023a
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR _none)
FetchContent_MakeAvailable(vigemclient imgui json scssdk)

add_library(vigem STATIC ${vigemclient_SOURCE_DIR}/src/ViGEmClient.cpp)
target_include_directories(vigem PUBLIC ${vigemclient_SOURCE_DIR}/include)
target_compile_definitions(vigem PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(vigem PUBLIC setupapi)

add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_lib PUBLIC d3d11 dxgi d3dcompiler)

add_executable(VirtualSteering WIN32
    src/main.cpp
    src/Gamepad.cpp
    src/Keyboard.cpp
    src/MouseOut.cpp
    src/MouseWin.cpp
    src/Platform.cpp
    src/Update.cpp
    src/InputState.cpp
    src/net/Net.cpp
    src/net/UdpServer.cpp
    src/net/TcpServer.cpp
    src/net/BtServer.cpp
    src/net/Discovery.cpp
    src/net/Adb.cpp
    src/net/Session.cpp src/net/OpenTrack.cpp src/net/Devices.cpp src/net/Cockpit.cpp
    src/net/Crypto.cpp
    src/net/Trust.cpp
    src/profiles/Profiles.cpp
    src/telemetry/Telemetry.cpp src/telemetry/Recorder.cpp src/telemetry/IRacing.cpp src/telemetry/SimConnectFlight.cpp
    src/feedback/ForceFeedback.cpp
    src/studio/Studio.cpp
    src/analysis/Analyzer.cpp
    src/Screenshot.cpp
    res/app.rc)
target_include_directories(VirtualSteering PRIVATE src ${json_SOURCE_DIR}/include)
target_link_libraries(VirtualSteering PRIVATE vigem imgui_lib ws2_32 iphlpapi winmm shell32 ole32 gdiplus winhttp bcrypt)
if(MSVC)

    target_compile_options(VirtualSteering PRIVATE /utf-8 /W3 /wd4828)
endif()

add_executable(fake_phone tools/fake_phone.cpp)
target_include_directories(fake_phone PRIVATE src)
target_link_libraries(fake_phone PRIVATE ws2_32 winmm)
if(MSVC)
    target_compile_options(fake_phone PRIVATE /utf-8)
endif()

# Protocol v2 robustness tests (no ViGEm or UI needed).
add_executable(protocol_test tools/protocol_test.cpp src/InputState.cpp src/net/Session.cpp src/net/OpenTrack.cpp src/net/Devices.cpp src/net/Cockpit.cpp src/net/Crypto.cpp src/net/Trust.cpp src/telemetry/Telemetry.cpp src/telemetry/Recorder.cpp src/telemetry/IRacing.cpp src/telemetry/SimConnectFlight.cpp src/feedback/ForceFeedback.cpp)
target_include_directories(protocol_test PRIVATE src)
target_compile_definitions(protocol_test PRIVATE VS_VECTORS="${CMAKE_CURRENT_SOURCE_DIR}/../protocol/vectors.txt")
target_link_libraries(protocol_test PRIVATE ws2_32 bcrypt)
if(MSVC)
    target_compile_options(protocol_test PRIVATE /utf-8)
endif()

# Telemetry recording and session library tests.
add_executable(recorder_test tools/recorder_test.cpp src/telemetry/Recorder.cpp)
target_include_directories(recorder_test PRIVATE src)
target_link_libraries(recorder_test PRIVATE ws2_32)
if(MSVC)
    target_compile_options(recorder_test PRIVATE /utf-8)
endif()

add_executable(irsdk_test tools/irsdk_test.cpp src/telemetry/IRacing.cpp)
add_executable(simconnect_test tools/simconnect_test.cpp src/telemetry/SimConnectFlight.cpp)
target_include_directories(simconnect_test PRIVATE src)
target_include_directories(irsdk_test PRIVATE src)
if(MSVC)
    target_compile_options(irsdk_test PRIVATE /utf-8)
endif()

add_executable(mouse_test tools/mouse_test.cpp src/MouseOut.cpp)
target_include_directories(mouse_test PRIVATE src)
if(MSVC)
    target_compile_options(mouse_test PRIVATE /utf-8)
endif()

add_executable(analyzer_test tools/analyzer_test.cpp src/analysis/Analyzer.cpp src/telemetry/Recorder.cpp)
target_include_directories(analyzer_test PRIVATE src)
target_link_libraries(analyzer_test PRIVATE ws2_32)
if(MSVC)
    target_compile_options(analyzer_test PRIVATE /utf-8)
endif()

add_executable(session_tool tools/session_tool.cpp src/telemetry/Recorder.cpp)
target_include_directories(session_tool PRIVATE src)
target_link_libraries(session_tool PRIVATE ws2_32)
if(MSVC)
    target_compile_options(session_tool PRIVATE /utf-8)
endif()

# Hot-path timing baseline (prints numbers, never fails).
add_executable(perf_bench tools/perf_bench.cpp src/InputState.cpp src/net/Session.cpp src/net/OpenTrack.cpp src/net/Devices.cpp src/net/Cockpit.cpp src/net/Crypto.cpp src/net/Trust.cpp src/telemetry/Telemetry.cpp src/telemetry/Recorder.cpp src/telemetry/IRacing.cpp src/telemetry/SimConnectFlight.cpp src/feedback/ForceFeedback.cpp)
target_include_directories(perf_bench PRIVATE src)
target_link_libraries(perf_bench PRIVATE ws2_32 bcrypt)
if(MSVC)
    target_compile_options(perf_bench PRIVATE /utf-8)
endif()

# ETS2 / ATS telemetry plugin: users copy VirtualSteeringScs.dll into <game>\bin\win_x64\plugins
# (Studio > Game Integrations > Install plugin does it). Built next to VirtualSteering.exe.
add_library(VirtualSteeringScs SHARED plugins/scs/VirtualSteeringScs.cpp plugins/scs/VirtualSteeringScs.def)
target_include_directories(VirtualSteeringScs PRIVATE src ${scssdk_SOURCE_DIR}/include)
if(MSVC)
    target_compile_options(VirtualSteeringScs PRIVATE /utf-8)
endif()
add_dependencies(VirtualSteering VirtualSteeringScs)
