cmake_minimum_required(VERSION 3.24)
project(VirtualSteering LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT so the .exe runs without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
# Third-party sources only; we compile them ourselves (SOURCE_SUBDIR points nowhere so their CMake is skipped).
FetchContent_Declare(vigemclient
    GIT_REPOSITORY https://github.com/nefarius/ViGEmClient.git
    GIT_TAG master
    GIT_SHALLOW TRUE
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
FetchContent_MakeAvailable(vigemclient imgui json)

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
    src/InputState.cpp
    src/net/Net.cpp
    src/net/UdpServer.cpp
    src/net/TcpServer.cpp
    src/net/BtServer.cpp
    src/net/Discovery.cpp
    src/net/Adb.cpp
    src/net/Session.cpp
    src/profiles/Profiles.cpp
    src/telemetry/Telemetry.cpp
    src/feedback/ForceFeedback.cpp
    src/studio/Studio.cpp
    res/app.rc)
target_include_directories(VirtualSteering PRIVATE src ${json_SOURCE_DIR}/include)
target_link_libraries(VirtualSteering PRIVATE vigem imgui_lib ws2_32 iphlpapi winmm shell32 ole32)
if(MSVC)

    target_compile_options(VirtualSteering PRIVATE /utf-8 /W3 /wd4828)
endif()

add_executable(fake_phone tools/fake_phone.cpp)
target_include_directories(fake_phone PRIVATE src)
target_link_libraries(fake_phone PRIVATE ws2_32)
if(MSVC)
    target_compile_options(fake_phone PRIVATE /utf-8)
endif()

# Protocol v2 robustness tests (no ViGEm or UI needed).
add_executable(protocol_test tools/protocol_test.cpp)
target_include_directories(protocol_test PRIVATE src)
if(MSVC)
    target_compile_options(protocol_test PRIVATE /utf-8)
endif()
