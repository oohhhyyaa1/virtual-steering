// Virtual Steering PC receiver: phone input -> virtual Xbox 360 controller.
#include "Gamepad.h"
#include "InputState.h"
#include "Keyboard.h"
#include "net/Servers.h"
#include "net/Session.h"
#include "telemetry/SimConnectFlight.h"
#include "profiles/Profiles.h"
#include "studio/Studio.h"
#include "MouseOut.h"
#include "Platform.h"
#include "Screenshot.h"
#include "Version.h"

#include <winsock2.h>
#include <windows.h>
#include <timeapi.h>
#include <shellapi.h>
#include <d3d11.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

// ---------- D3D11 boilerplate (from the Dear ImGui example) ----------
ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swapChain = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;
UINT g_resizeW = 0, g_resizeH = 0;

void createRenderTarget() {
    ID3D11Texture2D* back = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back));
    g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
    back->Release();
}
void cleanupRenderTarget() { if (g_rtv) { g_rtv->Release(); g_rtv = nullptr; } }

bool createDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL level;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2,
        D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &level, &g_context);
    if (hr == DXGI_ERROR_UNSUPPORTED)  // no GPU driver: fall back to software
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
            D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &level, &g_context);
    if (FAILED(hr)) return false;
    createRenderTarget();
    return true;
}

void cleanupDevice() {
    cleanupRenderTarget();
    if (g_swapChain) g_swapChain->Release();
    if (g_context) g_context->Release();
    if (g_device) g_device->Release();
}

// ---------- system tray ----------
constexpr UINT WM_TRAY = WM_APP + 1;        // tray icon events
constexpr UINT WM_SHOW_APP = WM_APP + 2;    // a second copy was launched: bring this one back
constexpr UINT ID_TRAY_OPEN = 1001, ID_TRAY_QUIT = 1002;
NOTIFYICONDATAW g_tray{};
bool g_trayHintShown = false;

void addTrayIcon(HWND hwnd, HINSTANCE inst) {
    g_tray.cbSize = sizeof g_tray;
    g_tray.hWnd = hwnd;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_tray.uCallbackMessage = WM_TRAY;
    g_tray.hIcon = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    wcscpy_s(g_tray.szTip, L"Virtual Steering: running");
    Shell_NotifyIconW(NIM_ADD, &g_tray);
}

void showWindowFromTray(HWND hwnd) {
    ShowWindow(hwnd, SW_SHOW);
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
}

void hideToTray(HWND hwnd) {
    ShowWindow(hwnd, SW_HIDE);
    if (!g_trayHintShown) {   // tell the user once per run where the app went
        g_trayHintShown = true;
        g_tray.uFlags = NIF_INFO;
        wcscpy_s(g_tray.szInfoTitle, L"Virtual Steering is still running");
        wcscpy_s(g_tray.szInfo, L"Your phone stays connected. Click the tray icon to open it, right-click > Quit to exit.");
        g_tray.dwInfoFlags = NIIF_INFO;
        Shell_NotifyIconW(NIM_MODIFY, &g_tray);
        g_tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    }
}

LRESULT WINAPI wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) { g_resizeW = LOWORD(lp); g_resizeH = HIWORD(lp); }
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_CLOSE:          // the X button hides to the tray; Quit in the tray menu really exits
        hideToTray(hwnd);
        return 0;
    case WM_SHOW_APP:
        showWindowFromTray(hwnd);
        return 0;
    case WM_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK) {
            showWindowFromTray(hwnd);
        } else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, ID_TRAY_OPEN, L"Open Virtual Steering");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, ID_TRAY_QUIT, L"Quit");
            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);   // so the menu closes when clicking elsewhere
            UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
            if (cmd == ID_TRAY_OPEN) showWindowFromTray(hwnd);
            else if (cmd == ID_TRAY_QUIT) DestroyWindow(hwnd);
        }
        return 0;
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &g_tray);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------- settings ----------
std::wstring iniPath() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return (std::filesystem::path(buf).parent_path() / L"VirtualSteering.ini").wstring();
}

} // namespace

// Display scale (1.25 at 125%). The layout is in 100% units; fonts are rasterized at the real pixel size and the
// finished geometry is scaled up, so text is drawn 1:1 instead of being bitmap-stretched by Windows (blurry).
static float g_ui = 1.f;

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    g_ui = std::max(1.f, GetDpiForSystem() / 96.f);
    // Only one copy may own the ports and the virtual pad.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"VirtualSteering.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Already running (maybe hidden in the tray): bring that window back instead of starting twice.
        if (HWND other = FindWindowW(L"VirtualSteering", nullptr)) PostMessageW(other, WM_SHOW_APP, 0, 0);
        return 0;
    }
    vs::winsockInit();
    const bool startInTray = cmdLine && wcsstr(cmdLine, L"--tray");

    // Profiles: PC-side settings live in %APPDATA%\VirtualSteering\profiles\<id>.json (1.x .ini migrated into "general").
    const std::wstring ini = iniPath();
    vs::ProfileManager profiles;
    profiles.load(ini);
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
    // Scripting aid: `VirtualSteering.exe --pair-file=<path>` starts a pairing at launch and writes the 6-digit code to that file
    // (the window shows it too). `--require-pairing` / `--allow-unpaired` set the Wi-Fi policy.
    if (cmdLine) {
        if (const wchar_t* pf = wcsstr(cmdLine, L"--pair-file=")) {
            std::wstring path = pf + 12;
            if (!path.empty() && path[0] == L'"') { path.erase(0, 1); path = path.substr(0, path.find(L'"')); }
            else path = path.substr(0, path.find(L' '));
            std::string code = trust.beginPairing();
            if (!code.empty()) { std::ofstream f{std::filesystem::path(path), std::ios::trunc}; f << code; }
        }
        if (wcsstr(cmdLine, L"--require-pairing")) trust.setRequirePairing(true);
        if (wcsstr(cmdLine, L"--allow-unpaired")) trust.setRequirePairing(false);
        // `--page=analyzer` opens that Studio page; `--analyze=<file.vsr>` opens a recording in the Analyzer (scripting and checks).
        if (const wchar_t* pg = wcsstr(cmdLine, L"--page=")) { std::wstring w(pg + 7); w = w.substr(0, w.find(L' ')); vs::studioOpenPage(std::string(w.begin(), w.end()).c_str()); }
        if (const wchar_t* an = wcsstr(cmdLine, L"--analyze=")) {
            std::wstring w(an + 10);
            if (!w.empty() && w[0] == L'"') { w.erase(0, 1); w = w.substr(0, w.find(L'"')); } else w = w.substr(0, w.find(L' '));
            vs::studioAnalyze(std::filesystem::path(w).string());
        }
    }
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
    keyMap.load(ini);
    std::mutex keyMapMu;

    // Virtual controller + keyboard, fed by an output loop at 250 Hz. Nothing else runs on this thread.
    vs::InputState state;
    vs::Gamepad pad;
    bool padOk = pad.connect(&state);   // game rumble flows back through `state` to the phone
    std::atomic<bool> quit = false;
    std::thread output([&] {
        timeBeginPeriod(1);
        vs::KeyboardOut keys;
        vs::MouseDriver mouseDrv;
        std::string mouseErr;
        std::unique_ptr<vs::MouseSink> mouse = vs::makeSystemMouse(&mouseErr);   // created once; never in the loop
        if (!mouse) activity.add("Virtual mouse unavailable: " + mouseErr);
        while (!quit) {
            state.outputLoop.begin();
            vs::Snapshot s = state.snapshot();
            auto mode = static_cast<vs::OutputMode>(outputMode.load());
            bool usePad = mode != vs::OutputMode::Keyboard;
            bool useKeys = mode != vs::OutputMode::Controller;
            pad.update(usePad ? s.packet : vs::neutralPacket(), {invertPitch, rudderStick});
            vs::KeyMap km;
            { std::lock_guard lock(keyMapMu); km = keyMap; }
            keys.update(s.packet, km, useKeys && s.live);
            if (mouse) mouseDrv.update(s.packet, mouseCfg.poll(), s.live, std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(), *mouse);
            state.outputLoop.end();
            Sleep(4);
        }
        keys.releaseAll();
        if (mouse) mouseDrv.releaseAll(*mouse);
        timeEndPeriod(1);
    });

    vs::UdpServer udp; vs::TcpServer tcp; vs::BtServer bt; vs::Discovery disc; vs::AdbBridge adb;
    for (vs::Worker* w : std::initializer_list<vs::Worker*>{&udp, &tcp, &bt, &disc, &adb}) w->start(state, hub);

    // Window
    HICON appIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));   // res/app.ico
    WNDCLASSEXW wc{sizeof wc, CS_CLASSDC, wndProc, 0, 0, inst, appIcon,
                   nullptr, nullptr, nullptr, L"VirtualSteering", appIcon};
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Virtual Steering Studio", WS_OVERLAPPEDWINDOW, 80, 50, int(1240 * g_ui), int(820 * g_ui),
                              nullptr, nullptr, inst, nullptr);
    if (!createDevice(hwnd)) {
        MessageBoxW(nullptr, L"Could not start Direct3D 11.", L"Virtual Steering", MB_ICONERROR);
        return 1;
    }
    BOOL dark = TRUE;   // dark title bar to match
    using DwmSet = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    if (HMODULE dwm = LoadLibraryW(L"dwmapi.dll"))
        if (auto f = reinterpret_cast<DwmSet>(GetProcAddress(dwm, "DwmSetWindowAttribute"))) f(hwnd, 20, &dark, sizeof dark);
    if (!startInTray) { ShowWindow(hwnd, SW_SHOWDEFAULT); UpdateWindow(hwnd); }
    addTrayIcon(hwnd, inst);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2022, 0x2022, 0x25CF, 0x25CF, 0};
    ImFontConfig fc;
    fc.OversampleH = 3; fc.OversampleV = 2;   // smoother edges at fractional positions
    auto font = [&](const char* file, float px) {
        return io.Fonts->AddFontFromFileTTF(file, std::round(px * g_ui), &fc, ranges);
    };
    // Segoe UI Variable (Windows 11) is the crisper modern UI face; fall back to classic Segoe UI.
    bool variable = GetFileAttributesW(L"C:\\Windows\\Fonts\\SegUIVar.ttf") != INVALID_FILE_ATTRIBUTES;
    const char* regular = variable ? "C:\\Windows\\Fonts\\SegUIVar.ttf" : "C:\\Windows\\Fonts\\segoeui.ttf";
    ImFont* body = font(regular, 16.5f);
    if (!body) io.Fonts->AddFontDefault();
    ImFont* big = font("C:\\Windows\\Fonts\\seguisb.ttf", 30.0f);
    ImFont* huge = font("C:\\Windows\\Fonts\\seguisb.ttf", 76.0f);
    ImFont* smallFont = font(regular, 13.5f);
    ImFont* titleFont = font("C:\\Windows\\Fonts\\seguisb.ttf", 21.0f);
    io.FontGlobalScale = 1.f / g_ui;
    vs::applyStudioTheme();
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    std::vector<std::string> ips = vs::localIPv4Addresses();
    int ipRefresh = 0;
    vs::UpdateCheck update;
    vs::StudioContext studio{state, hub, profiles, detector, telemetry, ffb, padOk, pad.error(),
        {{"Wi-Fi", &udp}, {"Discovery", &disc}, {"USB (adb)", &adb}, {"USB link", &tcp}, {"Bluetooth", &bt}},
        invertPitch, rudderStick, outputMode, keyMap, keyMapMu, ini, saveActive, reloadActive, vs::hostName(), &ips, activity, update,
        big, huge, smallFont, titleFont, &recorder};
    activity.add("Virtual Steering Studio started");
    update.start(VS_VERSION);

    vs::ShotWorker shotWorker;   // declared after hub and activity, so it is joined before they go away
    bool done = false;
    std::chrono::steady_clock::time_point nextKeys{};
    while (!done) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;
        // A profile switch (game detected / closed / picked by hand) loads that profile's PC settings.
        uint32_t gen;
        vs::ActiveProfile act = hub.active(&gen);
        if (gen != appliedGen) { appliedGen = gen; applyProfile(profiles.get(act.id)); }
        if (auto t = std::chrono::steady_clock::now(); t >= nextKeys) {   // key signs on the phone
            nextKeys = t + std::chrono::milliseconds(500);
            std::lock_guard lock(keyMapMu);
            hub.setKeys(vs::keysPayload(outputMode, keyMap));
        }
        if (!shotWorker.busy() && hub.takeShotRequest()) {   // phone pressed SHOT: capture off the UI thread
            shotWorker.start([&hub, &activity] {
                auto data = std::make_shared<std::vector<uint8_t>>();
                std::string name; std::wstring path;
                bool ok = vs::captureScreenshot(*data, name, path);
                activity.add(ok ? "Screenshot saved: " + name : std::string("Screenshot failed"));
                hub.setShot(ok, name, data);
            });
        }
        if (!IsWindowVisible(hwnd)) {   // hidden in the tray: no drawing, just keep handling messages
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 200, QS_ALLINPUT);
            continue;
        }
        if (g_resizeW) {
            cleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeW = g_resizeH = 0;
            createRenderTarget();
        }
        if (++ipRefresh > 300) { ips = vs::localIPv4Addresses(); ipRefresh = 0; }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        // Win32 reports physical pixels; the UI works in 100% units.
        io.DisplaySize.x /= g_ui; io.DisplaySize.y /= g_ui;
        for (ImGuiInputEvent& e : ImGui::GetCurrentContext()->InputEventsQueue)
            if (e.Type == ImGuiInputEventType_MousePos && e.MousePos.PosX > -FLT_MAX / 2) { e.MousePos.PosX /= g_ui; e.MousePos.PosY /= g_ui; }
        ImGui::NewFrame();
        vs::drawStudio(studio);
        ImGui::Render();
        const float clear[4] = {0.027f, 0.039f, 0.063f, 1};
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_context->ClearRenderTargetView(g_rtv, clear);
        ImDrawData* dd = ImGui::GetDrawData();
        if (g_ui != 1.f) {   // scale the finished frame to real pixels
            for (ImDrawList* l : dd->CmdLists) for (ImDrawVert& v : l->VtxBuffer) { v.pos.x *= g_ui; v.pos.y *= g_ui; }
            dd->ScaleClipRects(ImVec2(g_ui, g_ui));
            dd->DisplaySize.x *= g_ui; dd->DisplaySize.y *= g_ui;
        }
        ImGui_ImplDX11_RenderDrawData(dd);
        g_swapChain->Present(1, 0);
    }

    for (vs::Worker* w : std::initializer_list<vs::Worker*>{&udp, &tcp, &bt, &disc, &adb}) w->stop();
    detector.stop();
    telemetry.stop();
    quit = true;
    output.join();

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    cleanupDevice();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    WSACleanup();
    CloseHandle(single);
    return 0;
}
