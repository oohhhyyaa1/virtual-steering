// Virtual Steering PC receiver: phone input -> virtual Xbox 360 controller.
#include "Gamepad.h"
#include "InputState.h"
#include "Keyboard.h"
#include "net/Servers.h"
#include "net/Session.h"
#include "profiles/Profiles.h"

#include <winsock2.h>
#include <windows.h>
#include <timeapi.h>
#include <shellapi.h>
#include <d3d11.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <atomic>
#include <filesystem>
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

// ---------- UI helpers ----------
const ImVec4 kGreen(0.30f, 0.85f, 0.45f, 1), kRed(0.95f, 0.35f, 0.30f, 1), kGrey(0.6f, 0.6f, 0.6f, 1);

void statusLine(const char* label, vs::Worker& w) {
    ImGui::TextColored(w.ok() ? kGreen : kRed, "  ●");
    ImGui::SameLine();
    ImGui::Text("%-10s %s", label, w.status().c_str());
}

void centeredBar(const char* label, int16_t v) {
    float f = (v / 32767.0f + 1.0f) * 0.5f;
    char overlay[32];
    snprintf(overlay, sizeof overlay, "%+.0f%%", v / 327.67f);
    ImGui::Text("%-9s", label);
    ImGui::SameLine(90);
    ImGui::ProgressBar(f, ImVec2(-1, 0), overlay);
}

void triggerBar(const char* label, uint16_t v) {
    char overlay[32];
    snprintf(overlay, sizeof overlay, "%.0f%%", v / 655.35f);
    ImGui::Text("%-9s", label);
    ImGui::SameLine(90);
    ImGui::ProgressBar(v / 65535.0f, ImVec2(-1, 0), overlay);
}

void buttonLamp(const char* name, bool on) {
    ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(0.2f, 0.7f, 0.35f, 1) : ImVec4(0.2f, 0.2f, 0.22f, 1));
    ImGui::Button(name, ImVec2(52, 0));
    ImGui::PopStyleColor();
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    // Only one copy may own the ports and the virtual pad.
    HANDLE single = CreateMutexW(nullptr, TRUE, L"VirtualSteering.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        // Already running (maybe hidden in the tray): bring that window back instead of starting twice.
        if (HWND other = FindWindowW(L"VirtualSteering", nullptr)) PostMessageW(other, WM_SHOW_APP, 0, 0);
        return 0;
    }
    vs::winsockInit();

    // Settings
    const std::wstring ini = iniPath();
    // Profiles: PC-side settings live in %APPDATA%\VirtualSteering\profiles\<id>.json (1.x .ini migrated into "general").
    vs::ProfileManager profiles;
    profiles.load(ini);
    vs::Hub hub;
    vs::Profile general = profiles.get("general");
    std::atomic<bool> invertPitch = general.invertPitch;
    std::atomic<bool> rudderStick = general.rudderOnRightStick;
    std::atomic<int> outputMode = general.outputMode;
    std::string activeId = "general";
    uint32_t appliedGen = 0;
    auto applyProfile = [&](const vs::Profile& pr) {
        invertPitch = pr.invertPitch;
        rudderStick = pr.rudderOnRightStick;
        outputMode = pr.outputMode;
        activeId = pr.id;
    };
    hub.setActive({general.id, general.name, static_cast<uint8_t>(general.mode), 1});
    vs::GameDetector detector;
    detector.start(profiles, [&](const std::string& id, int reason) {
        vs::Profile pr = profiles.get(id);
        hub.setActive({pr.id, pr.name, static_cast<uint8_t>(pr.mode), static_cast<uint8_t>(reason)});
    });
    auto saveActive = [&] {
        vs::Profile pr = profiles.get(activeId);
        pr.invertPitch = invertPitch; pr.rudderOnRightStick = rudderStick; pr.outputMode = outputMode;
        profiles.save(pr);
    };

    vs::KeyMap keyMap;
    keyMap.load(ini);
    std::mutex keyMapMu;

    // Virtual controller + keyboard, fed by an output loop at 250 Hz
    vs::InputState state;
    vs::Gamepad pad;
    bool padOk = pad.connect(&state);   // game rumble flows back through `state` to the phone
    std::atomic<bool> quit = false;
    std::thread output([&] {
        timeBeginPeriod(1);
        vs::KeyboardOut keys;
        while (!quit) {
            vs::Snapshot s = state.snapshot();
            auto mode = static_cast<vs::OutputMode>(outputMode.load());
            bool usePad = mode != vs::OutputMode::Keyboard;
            bool useKeys = mode != vs::OutputMode::Controller;
            pad.update(usePad ? s.packet : vs::neutralPacket(), {invertPitch, rudderStick});
            vs::KeyMap km;
            { std::lock_guard lock(keyMapMu); km = keyMap; }
            keys.update(s.packet, km, useKeys && s.live);
            Sleep(4);
        }
        keys.releaseAll();
        timeEndPeriod(1);
    });

    vs::UdpServer udp; vs::TcpServer tcp; vs::BtServer bt; vs::Discovery disc; vs::AdbBridge adb;
    for (vs::Worker* w : std::initializer_list<vs::Worker*>{&udp, &tcp, &bt, &disc, &adb}) w->start(state, hub);

    // Window
    HICON appIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));   // res/app.ico
    WNDCLASSEXW wc{sizeof wc, CS_CLASSDC, wndProc, 0, 0, inst, appIcon,
                   nullptr, nullptr, nullptr, L"VirtualSteering", appIcon};
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"Virtual Steering", WS_OVERLAPPEDWINDOW, 100, 60, 600, 860,
                              nullptr, nullptr, inst, nullptr);
    if (!createDevice(hwnd)) {
        MessageBoxW(nullptr, L"Could not start Direct3D 11.", L"Virtual Steering", MB_ICONERROR);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);
    addTrayIcon(hwnd, inst);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImFontConfig fc;
    fc.SizePixels = 16;
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x25CF, 0x25CF, 0};
    io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 18.0f, &fc, ranges) || io.Fonts->AddFontDefault(&fc);
    ImGui::StyleColorsDark();
    {   // same night-dashboard look as the phone app
        ImGuiStyle& st = ImGui::GetStyle();
        st.FrameRounding = 6; st.GrabRounding = 6; st.WindowPadding = ImVec2(14, 12);
        ImVec4* c = st.Colors;
        c[ImGuiCol_WindowBg] = ImVec4(0.04f, 0.06f, 0.18f, 1);
        c[ImGuiCol_FrameBg] = ImVec4(0.09f, 0.12f, 0.32f, 1);
        c[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.18f, 0.42f, 1);
        c[ImGuiCol_Button] = ImVec4(0.11f, 0.14f, 0.36f, 1);
        c[ImGuiCol_ButtonHovered] = ImVec4(0.30f, 0.24f, 0.70f, 1);
        c[ImGuiCol_ButtonActive] = ImVec4(0.49f, 0.36f, 1.00f, 1);
        c[ImGuiCol_Header] = ImVec4(0.18f, 0.16f, 0.45f, 1);
        c[ImGuiCol_HeaderHovered] = ImVec4(0.30f, 0.24f, 0.70f, 1);
        c[ImGuiCol_CheckMark] = ImVec4(0.24f, 0.90f, 1.00f, 1);
        c[ImGuiCol_PlotHistogram] = ImVec4(0.24f, 0.90f, 1.00f, 1);
        c[ImGuiCol_Separator] = ImVec4(0.56f, 0.55f, 1.00f, 0.35f);
        c[ImGuiCol_Text] = ImVec4(0.93f, 0.94f, 1.00f, 1);
        c[ImGuiCol_TableRowBgAlt] = ImVec4(0.09f, 0.12f, 0.30f, 0.5f);
    }
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    std::vector<std::string> ips = vs::localIPv4Addresses();
    int ipRefresh = 0;
    const std::string host = vs::hostName();

    bool done = false;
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
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);

        // Virtual controller
        ImGui::SeparatorText("Virtual Xbox 360 controller");
        if (padOk) ImGui::TextColored(kGreen, "  ● Active: games see it as a normal Xbox controller");
        else ImGui::TextColored(kRed, "  ● %s", pad.error().c_str());

        // Profile
        ImGui::SeparatorText("Profile");
        {
            auto list = profiles.list();
            std::string pin = detector.pinned();
            std::string preview = pin.empty() ? "Auto (detect game)" : profiles.get(pin).name;
            ImGui::SetNextItemWidth(260);
            if (ImGui::BeginCombo("##profile", preview.c_str())) {
                if (ImGui::Selectable("Auto (detect game)", pin.empty())) detector.pin("");
                for (auto& pr : list)
                    if (ImGui::Selectable(pr.name.c_str(), pin == pr.id)) detector.pin(pr.id);
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::Text("Active: %s", act.name.c_str());
            std::string exe = detector.detectedExe();
            if (!exe.empty()) { ImGui::SameLine(); ImGui::TextDisabled("(%s running)", exe.c_str()); }
            vs::PhoneInfo ph = hub.phone();
            if (ph.v2) {
                bool synced = ph.ackedId == act.id;
                ImGui::TextColored(synced ? kGreen : kGrey, "  ● Phone %s", synced ? "is using this profile" : "switching profile...");
            } else {
                ImGui::TextDisabled("  Phone app 1.x: profile is PC-side only");
            }
            if (ImGui::SmallButton("Open profiles folder"))
                ShellExecuteW(nullptr, L"open", profiles.folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            for (auto& pb : profiles.problems()) ImGui::TextColored(kRed, "  %s", pb.c_str());
        }

        // Phone link
        vs::Snapshot s = state.snapshot();
        ImGui::SeparatorText("Phone");
        if (s.live)
        {
            ImGui::TextColored(kGreen, "  ● Connected via %s (%s), %s mode, %.0f updates/s", vs::sourceName(s.source),
                               s.peer.c_str(), s.packet.mode == 1 ? "plane" : "car", s.packetsPerSec);
            vs::PhoneInfo ph = hub.phone();
            float loss = state.lossPermille() / 10.0f;
            bool unstable = loss > 2 || (ph.v2 && !ph.heartbeat);
            ImGui::TextColored(unstable ? ImVec4(1, 0.6f, 0.2f, 1) : kGreen, "    %s · loss %.1f%%%s%s",
                               unstable ? "Unstable" : "Healthy", loss,
                               ph.v2 ? " · protocol v2 · app " : " · protocol v1", ph.v2 ? ph.appVersion.c_str() : "");
        }
        else
            ImGui::TextColored(kGrey, "  ● Waiting for the phone app... (controls held at center)");

        ImGui::SeparatorText("Connections");
        statusLine("Wi-Fi", udp);
        statusLine("Discovery", disc);
        statusLine("USB", adb);
        statusLine("USB link", tcp);
        statusLine("Bluetooth", bt);
        ImGui::Text("  This PC: %s", host.c_str());
        for (auto& ip : ips) { ImGui::SameLine(); ImGui::TextColored(ImVec4(0.55f, 0.75f, 1, 1), " %s", ip.c_str()); }

        // Live input
        ImGui::SeparatorText("Live input");
        const vs::Packet& p = s.packet;
        bool plane = p.mode == 1;
        centeredBar(plane ? "Roll" : "Steering", p.steer);
        centeredBar("Pitch", p.pitch);
        centeredBar("Rudder", p.rudder);
        triggerBar(plane ? "Throttle" : "Gas", p.throttle);
        triggerBar("Brake", p.brake);
        const struct { const char* n; uint32_t b; } lamps[] = {
            {"A", vs::BtnA}, {"B", vs::BtnB}, {"X", vs::BtnX}, {"Y", vs::BtnY}, {"LB", vs::BtnLB}, {"RB", vs::BtnRB},
            {"Back", vs::BtnBack}, {"Start", vs::BtnStart}, {"Up", vs::BtnDUp}, {"Down", vs::BtnDDown},
            {"Left", vs::BtnDLeft}, {"Right", vs::BtnDRight}, {"LS", vs::BtnLThumb}, {"RS", vs::BtnRThumb}};
        for (int i = 0; i < 14; ++i) {
            if (i % 7) ImGui::SameLine();
            buttonLamp(lamps[i].n, p.buttons & lamps[i].b);
        }

        // Mapping
        ImGui::SeparatorText("Mapping");
        bool inv = invertPitch, rs = rudderStick;
        bool changed = ImGui::Checkbox("Invert pitch", &inv);
        ImGui::SameLine(200);
        changed |= ImGui::Checkbox("Rudder on right stick (off = LB/RB)", &rs);
        if (changed) {
            invertPitch = inv;
            rudderStick = rs;
            saveActive();
        }
        ImGui::TextDisabled("Sticks: steer/roll = left X, pitch = left Y, rudder = right X. Gas = RT, brake = LT.");

        // Rumble coming from the game
        ImGui::SeparatorText("Rumble from game (sent to phone)");
        triggerBar("Heavy", static_cast<uint16_t>(state.rumbleLarge() * 257));
        triggerBar("Light", static_cast<uint16_t>(state.rumbleSmall() * 257));

        // Output: controller, keyboard or both
        ImGui::SeparatorText("Output to games");
        int om = outputMode;
        bool omChanged = ImGui::RadioButton("Xbox controller", &om, 0);
        ImGui::SameLine(); omChanged |= ImGui::RadioButton("Keyboard", &om, 1);
        ImGui::SameLine(); omChanged |= ImGui::RadioButton("Both", &om, 2);
        if (omChanged) {
            outputMode = om;
            saveActive();
        }
        ImGui::TextDisabled("Keyboard = for games without controller support. Keys go to the game window in front.");

        if (om != 0 && ImGui::CollapsingHeader("Keyboard keys", ImGuiTreeNodeFlags_DefaultOpen)) {
            static int editMode = 0;           // 0 car, 1 plane
            static int binding = -1;           // action waiting for a key press
            static bool waitRelease = false;   // ignore keys already held when binding started
            ImGui::RadioButton("Car keys", &editMode, 0); ImGui::SameLine();
            ImGui::RadioButton("Plane keys", &editMode, 1); ImGui::SameLine(0, 30);
            if (ImGui::SmallButton("Reset to defaults")) {
                std::lock_guard lock(keyMapMu);
                vs::KeyMap d; d.setDefaults();
                for (int a = 0; a < vs::kKeyActionCount; ++a) keyMap.vk[editMode][a] = d.vk[editMode][a];
                keyMap.save(ini);
                binding = -1;
            }
            ImGui::TextDisabled("Click a key box, then press the key. Analog inputs pulse the key (40%% steer = held 40%% of the time).");

            // Capture the next key press for the action being bound (mouse buttons excluded).
            if (binding >= 0) {
                bool any = false;
                int pressed = 0;
                for (int vk = 0x08; vk <= 0xFE; ++vk) {
                    if (GetAsyncKeyState(vk) & 0x8000) {
                        any = true;
                        // skip generic Shift/Ctrl/Alt in favour of the left/right specific codes
                        if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && !pressed) pressed = vk;
                    }
                }
                if (waitRelease) { if (!any) waitRelease = false; }
                else if (pressed) {
                    std::lock_guard lock(keyMapMu);
                    keyMap.vk[editMode][binding] = static_cast<uint16_t>(pressed);
                    keyMap.save(ini);
                    binding = -1;
                }
            }

            if (ImGui::BeginTable("keys", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                for (int a = 0; a < vs::kKeyActionCount; ++a) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(vs::actionName(editMode, a));
                    ImGui::TableNextColumn();
                    ImGui::PushID(a);
                    uint16_t vk;
                    { std::lock_guard lock(keyMapMu); vk = keyMap.vk[editMode][a]; }
                    std::string label = binding == a ? "press a key..." : vs::keyName(vk);
                    if (ImGui::Button(label.c_str(), ImVec2(160, 0))) { binding = a; waitRelease = true; }
                    ImGui::SameLine();
                    if (ImGui::SmallButton("clear")) {
                        std::lock_guard lock(keyMapMu);
                        keyMap.vk[editMode][a] = 0;
                        keyMap.save(ini);
                        if (binding == a) binding = -1;
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
        }

        ImGui::End();
        ImGui::Render();
        const float clear[4] = {0.08f, 0.08f, 0.09f, 1};
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_context->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swapChain->Present(1, 0);
    }

    for (vs::Worker* w : std::initializer_list<vs::Worker*>{&udp, &tcp, &bt, &disc, &adb}) w->stop();
    detector.stop();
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
