// Virtual Steering Studio for Linux: the same window as on Windows (GLFW + OpenGL), around the same receiver as the
// terminal app: phone -> virtual Xbox 360 pad through uinput.
#include "InputState.h"
#include "Keyboard.h"
#include "MouseOut.h"
#include "Platform.h"
#include "Screenshot.h"
#include "Version.h"
#include "linux/UinputPad.h"
#include "net/Servers.h"
#include "net/Session.h"
#include "telemetry/SimConnectFlight.h"
#include "profiles/Profiles.h"
#include "studio/Studio.h"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <imgui_internal.h>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

std::atomic<bool> g_quit{false};
void onSignal(int) { g_quit = true; }

// Only one copy may own the ports and the virtual pad. The lock goes away with the process.
bool singleInstance() {
    std::error_code ec;
    fs::create_directories(vs::platform::configDir(), ec);
    int fd = open((vs::platform::configDir() / "studio.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    return fd < 0 || flock(fd, LOCK_EX | LOCK_NB) == 0;
}

// First font that exists. Plain static files only: the font loader shows variable fonts at their thinnest weight.
std::string findFont(bool bold) {
    const std::vector<std::string> files = bold
        ? std::vector<std::string>{"noto/NotoSans-SemiBold.ttf", "noto/NotoSans-Bold.ttf", "opensans/OpenSans-Semibold.ttf",
              "liberation/LiberationSans-Bold.ttf", "liberation2/LiberationSans-Bold.ttf", "dejavu/DejaVuSans-Bold.ttf",
              "google-noto/NotoSans-SemiBold.ttf", "dejavu-sans-fonts/DejaVuSans-Bold.ttf", "DejaVuSans-Bold.ttf"}
        : std::vector<std::string>{"noto/NotoSans-Regular.ttf", "opensans/OpenSans-Regular.ttf",
              "liberation/LiberationSans-Regular.ttf", "liberation2/LiberationSans-Regular.ttf", "dejavu/DejaVuSans.ttf",
              "google-noto/NotoSans-Regular.ttf", "dejavu-sans-fonts/DejaVuSans.ttf", "DejaVuSans.ttf"};
    for (const char* root : {"/usr/share/fonts/truetype/", "/usr/share/fonts/", "/usr/share/fonts/TTF/", "/usr/local/share/fonts/"})
        for (auto& f : files) { std::error_code ec; if (fs::exists(root + f, ec)) return root + f; }
    return {};
}

// App icon: a steering wheel, drawn here so nothing has to be installed next to the program.
void setIcon(GLFWwindow* w) {
    constexpr int n = 64;
    std::vector<unsigned char> px(n * n * 4, 0);
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
        float dx = x - 31.5f, dy = y - 31.5f, d = std::hypot(dx, dy);
        auto edge = [](float v) { return std::clamp(v + 0.5f, 0.f, 1.f); };   // one pixel of smoothing
        float rim = std::min(edge(30.f - d), edge(d - 22.f));
        float hub = edge(9.f - d);
        float spoke = d > 24 ? 0 : std::max(edge(3.5f - std::fabs(dy)), dy > 0 ? edge(3.5f - std::fabs(dx)) : 0.f);
        float a = std::max({rim, hub, spoke});
        unsigned char* p = &px[(y * n + x) * 4];
        p[0] = 36; p[1] = 168; p[2] = 255; p[3] = static_cast<unsigned char>(a * 255);
    }
    GLFWimage img{n, n, px.data()};
    glfwSetWindowIcon(w, 1, &img);
}

} // namespace

int main(int argc, char** argv) {
    bool minimized = false;
    std::string version = VS_VERSION;   // tests can pretend to be an older one
    std::string capture;   // tests: save the window as a .ppm picture after a moment, then quit
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--minimized")) minimized = true;
        else if (!std::strcmp(argv[i], "--capture") && i + 1 < argc) capture = argv[++i];
        else if (!std::strcmp(argv[i], "--pretend-version") && i + 1 < argc) version = argv[++i];
        else if (!std::strcmp(argv[i], "--page") && i + 1 < argc) vs::setStudioPage(std::atoi(argv[++i]));
        else {
            std::printf("Virtual Steering Studio %s for Linux\n\nUsage: virtual-steering-studio [--minimized]\n"
                        "Without a desktop, use the terminal app: virtual-steering\n", VS_VERSION);
            return std::strcmp(argv[i], "--help") ? 2 : 0;
        }
    }
    if (capture.empty() && !singleInstance()) { std::fprintf(stderr, "Virtual Steering Studio is already running.\n"); return 0; }
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGPIPE, SIG_IGN);

    glfwSetErrorCallback([](int, const char* m) { std::fprintf(stderr, "Window: %s\n", m); });
    if (!glfwInit()) { std::fprintf(stderr, "No desktop found. Use the terminal app instead: virtual-steering\n"); return 1; }

    // Everything below mirrors the Windows main.cpp.
    vs::ProfileManager profiles;
    profiles.load(L"");
    vs::Hub hub;
    vs::SessionRecorder recorder;   // declared before the telemetry thread that feeds it, so it outlives it
    vs::TelemetryManager telemetry;
    vs::ForceFeedback ffb;
    vs::ActivityLog activity;
    hub.telemetry = &telemetry;
    recorder.setFolder(vs::platform::configDir() / "sessions");
    telemetry.setRecorder(&recorder);
    hub.ffb = &ffb;
    vs::TrustStore trust(vs::platform::configDir() / "trusted_phones.txt");
    hub.trust = &trust;
    hub.head.load(vs::platform::configDir() / "headtracking.txt");
    hub.devices.load(vs::platform::configDir() / "devices.txt");
    vs::loadSimConnectPath(vs::platform::configDir() / "simconnect_path.txt");
    telemetry.start();

    vs::Profile general = profiles.get("general");
    std::atomic<bool> invertPitch = general.invertPitch;
    std::atomic<bool> rudderStick = general.rudderOnRightStick;
    std::atomic<int> outputMode = general.outputMode;
    vs::MouseConfig mouseCfg;   // virtual mouse settings of the active profile (shooter mode)
    mouseCfg.set(general.mouse);
    std::string activeId = "general";
    uint32_t appliedGen = 0;
    auto applyProfile = [&](const vs::Profile& pr) {
        invertPitch = pr.invertPitch;
        rudderStick = pr.rudderOnRightStick;
        outputMode = pr.outputMode;
        mouseCfg.set(pr.mouse);
        ffb.setConfig(pr.ffb);
        telemetry.select(pr.gameId, pr.adapterEnabled ? pr.adapterType : "none", pr.adapterPort, pr.name);
        activeId = pr.id;
    };
    hub.setActive({general.id, general.name, static_cast<uint8_t>(general.mode), 1});
    vs::GameDetector detector;
    detector.start(profiles, [&](const std::string& id, int reason) {
        vs::Profile pr = profiles.get(id);
        hub.setActive({pr.id, pr.name, static_cast<uint8_t>(pr.mode), static_cast<uint8_t>(reason)});
        activity.add(reason == 0 ? "Game detected: " + pr.name : reason == 2 ? "Game closed: back to General" : "Profile selected: " + pr.name);
    });
    auto saveActive = [&] {
        vs::Profile pr = profiles.get(activeId);
        pr.invertPitch = invertPitch; pr.rudderOnRightStick = rudderStick; pr.outputMode = outputMode;
        profiles.save(pr);
    };
    auto reloadActive = [&] { applyProfile(profiles.get(activeId)); };

    vs::KeyMap keyMap;
    keyMap.load(L"");
    std::mutex keyMapMu;

    vs::InputState state;
    vs::UinputPad pad;
    const bool padOk = pad.connect(&state);
    if (!padOk) std::fprintf(stderr, "%s\n", pad.error().c_str());
    std::thread output([&] {
        vs::KeyboardOut keys;
        vs::MouseDriver mouseDrv;
        std::string mouseErr;
        std::unique_ptr<vs::MouseSink> mouse = vs::makeSystemMouse(&mouseErr);   // created once; never in the loop
        if (!mouse) { std::fprintf(stderr, "%s\n", mouseErr.c_str()); activity.add("Virtual mouse unavailable: " + mouseErr); }
        while (!g_quit) {
            state.outputLoop.begin();
            vs::Snapshot s = state.snapshot();
            auto mode = static_cast<vs::OutputMode>(outputMode.load());
            if (padOk) pad.update(mode != vs::OutputMode::Keyboard ? s.packet : vs::neutralPacket(), {invertPitch, rudderStick});
            vs::KeyMap km;
            { std::lock_guard lock(keyMapMu); km = keyMap; }
            keys.update(s.packet, km, mode != vs::OutputMode::Controller && s.live);
            if (mouse) mouseDrv.update(s.packet, mouseCfg.poll(), s.live, std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(), *mouse);
            state.outputLoop.end();
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
        keys.releaseAll();
        if (mouse) mouseDrv.releaseAll(*mouse);
        if (padOk) pad.update(vs::neutralPacket(), {invertPitch, rudderStick});
    });

    vs::UdpServer udp; vs::TcpServer tcp; vs::Discovery disc; vs::AdbBridge adb;
    std::vector<vs::NamedWorker> workers = {{"Wi-Fi", &udp}, {"Discovery", &disc}, {"USB (adb)", &adb}, {"USB link", &tcp}};
#ifdef VS_HAVE_BLUEZ
    vs::BtServer bt;
    workers.push_back({"Bluetooth", &bt});
#endif
    for (auto& w : workers) w.worker->start(state, hub);

    auto shutdown = [&](int code) {
        g_quit = true;
        for (auto& w : workers) w.worker->stop();
        detector.stop();
        telemetry.stop();
        output.join();
        glfwTerminate();
        return code;
    };

    // Window. The UI works in 100% units like on Windows; `ui` is the desktop's scale.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "virtual-steering-studio");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "virtual-steering-studio");
    float ui = 1.f, sy = 1.f;
    int ax = 0, ay = 0, aw = 1366, ah = 768;
    if (GLFWmonitor* mon = glfwGetPrimaryMonitor()) {
        glfwGetMonitorContentScale(mon, &ui, &sy);
        glfwGetMonitorWorkarea(mon, &ax, &ay, &aw, &ah);
    }
    ui = std::clamp(ui, 1.f, 4.f);
    int w0 = std::min(int(1240 * ui), aw - 40), h0 = std::min(int(820 * ui), ah - 60);
    GLFWwindow* window = glfwCreateWindow(w0, h0, "Virtual Steering Studio", nullptr, nullptr);
    if (!window) {
        std::fprintf(stderr, "Could not open an OpenGL 3 window. Use the terminal app instead: virtual-steering\n");
        return shutdown(1);
    }
    setIcon(window);
    glfwSetWindowSizeLimits(window, std::min(w0, int(900 * ui)), std::min(h0, int(600 * ui)), GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwMakeContextCurrent(window);
    glfwSwapInterval(capture.empty() ? 1 : 0);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2022, 0x2022, 0x25CF, 0x25CF, 0};
    ImFontConfig fc;
    fc.OversampleH = 3; fc.OversampleV = 2;
    const std::string regular = findFont(false), semibold = findFont(true);
    auto font = [&](const std::string& file, float px) -> ImFont* {
        return file.empty() ? nullptr : io.Fonts->AddFontFromFileTTF(file.c_str(), std::round(px * ui), &fc, ranges);
    };
    if (!font(regular, 16.0f)) io.Fonts->AddFontDefault();
    ImFont* big = font(semibold, 30.0f);
    ImFont* huge = font(semibold, 76.0f);
    ImFont* smallFont = font(regular, 13.0f);
    ImFont* titleFont = font(semibold, 21.0f);
    io.FontGlobalScale = 1.f / ui;
    vs::applyStudioTheme();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");

    std::vector<std::string> ips = vs::localIPv4Addresses();
    vs::UpdateCheck update;
    vs::StudioContext studio{state, hub, profiles, detector, telemetry, ffb, padOk, pad.error(), workers,
        invertPitch, rudderStick, outputMode, keyMap, keyMapMu, L"", saveActive, reloadActive, vs::hostName(), &ips, activity, update,
        big, huge, smallFont, titleFont, &recorder};
    activity.add("Virtual Steering Studio started");
    update.start(version);

    if (minimized) glfwIconifyWindow(window);
    glfwShowWindow(window);
    if (minimized) glfwIconifyWindow(window);   // some window managers only honor it once the window is mapped

    Clock::time_point nextKeys{}, nextIps = Clock::now() + std::chrono::seconds(5);
    vs::ShotWorker shotWorker;   // after hub and activity: joined before they are destroyed
    int frames = 0;
    while (!g_quit && !glfwWindowShouldClose(window)) {
        const bool hidden = glfwGetWindowAttrib(window, GLFW_ICONIFIED);
        if (hidden) glfwWaitEventsTimeout(0.2); else glfwPollEvents();

        uint32_t gen;
        vs::ActiveProfile act = hub.active(&gen);
        if (gen != appliedGen) { appliedGen = gen; applyProfile(profiles.get(act.id)); }
        auto now = Clock::now();
        if (now >= nextKeys) {
            nextKeys = now + std::chrono::milliseconds(500);
            std::lock_guard lock(keyMapMu);
            hub.setKeys(vs::keysPayload(outputMode, keyMap));
        }
        if (now >= nextIps) { nextIps = now + std::chrono::seconds(5); ips = vs::localIPv4Addresses(); }
        if (!shotWorker.busy() && hub.takeShotRequest()) {
            shotWorker.start([&hub, &activity] {
                auto data = std::make_shared<std::vector<uint8_t>>();
                std::string name; std::wstring path;
                bool ok = vs::captureScreenshot(*data, name, path);
                activity.add(ok ? "Screenshot saved: " + name : std::string("Screenshot failed: install scrot or grim"));
                hub.setShot(ok, name, data);
            });
        }
        if (hidden) continue;
        const auto frameStart = now;

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        // Wayland windows are already measured in scaled units, X11 ones in pixels: fbScale covers the first case.
        const ImVec2 fb = io.DisplayFramebufferScale;
        const float toUi = fb.x > 0 ? fb.x / ui : 1.f / ui;      // window units -> 100% units
        io.DisplaySize.x *= toUi; io.DisplaySize.y *= toUi;
        io.DisplayFramebufferScale = ImVec2(1, 1);
        for (ImGuiInputEvent& e : ImGui::GetCurrentContext()->InputEventsQueue)
            if (e.Type == ImGuiInputEventType_MousePos && e.MousePos.PosX > -FLT_MAX / 2) { e.MousePos.PosX *= toUi; e.MousePos.PosY *= toUi; }
        ImGui::NewFrame();
        vs::drawStudio(studio);
        ImGui::Render();

        int fw, fh;
        glfwGetFramebufferSize(window, &fw, &fh);
        glViewport(0, 0, fw, fh);
        glClearColor(0.027f, 0.039f, 0.063f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImDrawData* dd = ImGui::GetDrawData();
        if (ui != 1.f) {
            for (ImDrawList* l : dd->CmdLists) for (ImDrawVert& v : l->VtxBuffer) { v.pos.x *= ui; v.pos.y *= ui; }
            dd->ScaleClipRects(ImVec2(ui, ui));
        }
        dd->DisplaySize = ImVec2(float(fw), float(fh));
        ImGui_ImplOpenGL3_RenderDrawData(dd);
        if (!capture.empty() && ++frames == 90 + (version == VS_VERSION ? 0 : 600)) {
            std::vector<unsigned char> px(size_t(fw) * fh * 3);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, fw, fh, GL_RGB, GL_UNSIGNED_BYTE, px.data());
            if (FILE* f = std::fopen(capture.c_str(), "wb")) {
                std::fprintf(f, "P6\n%d %d\n255\n", fw, fh);
                for (int y = fh - 1; y >= 0; --y) std::fwrite(&px[size_t(y) * fw * 3], 1, size_t(fw) * 3, f);
                std::fclose(f);
            }
            g_quit = true;
        }
        glfwSwapBuffers(window);
        // Drivers without vsync (software rendering, remote desktops) would otherwise use a whole core.
        std::this_thread::sleep_until(frameStart + std::chrono::milliseconds(12));
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    return shutdown(0);
}
