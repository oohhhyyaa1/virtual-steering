#include "net/Servers.h"

#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <vector>
#include <sstream>

namespace fs = std::filesystem;

namespace vs {

namespace {

fs::path exeDir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(buf).parent_path();
}

// Looks next to the .exe first (release layout), then up the tree (dev build), then the usual SDK spot and PATH.
fs::path findAdb() {
    fs::path dir = exeDir();
    for (int up = 0; up < 5 && !dir.empty(); ++up, dir = dir.parent_path()) {
        for (auto rel : {L"platform-tools\\adb.exe", L"tools\\platform-tools\\adb.exe"}) {
            fs::path p = dir / rel;
            if (fs::exists(p)) return p;
        }
        if (dir == dir.parent_path()) break;
    }
    wchar_t local[MAX_PATH];
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) {
        fs::path p = fs::path(local) / L"Android\\Sdk\\platform-tools\\adb.exe";
        if (fs::exists(p)) return p;
    }
    wchar_t found[MAX_PATH];
    if (SearchPathW(nullptr, L"adb.exe", nullptr, MAX_PATH, found, nullptr)) return found;
    return {};
}

// Runs a command without a console window and returns its stdout.
std::string runCapture(const std::wstring& cmdLine, DWORD timeoutMs = 5000) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return {};
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    // Hand adb ONLY the output pipe. By default a child inherits every inheritable handle we own,
    // including our network sockets; the adb server keeps running after we exit and would keep our
    // ports 28777/28778 open, so the next start of this app found them "busy" and the phone got stuck.
    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<char> attrBuf(attrSize);
    auto* attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());
    InitializeProcThreadAttributeList(attrs, 1, 0, &attrSize);
    HANDLE inheritOnly[] = {wr};
    UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inheritOnly, sizeof inheritOnly, nullptr, nullptr);

    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdOutput = wr;
    si.StartupInfo.hStdError = wr;
    si.lpAttributeList = attrs;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = cmdLine;
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                             nullptr, nullptr, &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(attrs);
    CloseHandle(wr);
    std::string out;
    if (ok) {
        // The deadline covers reading as well as waiting: a child that hangs while holding the pipe open (or an adb
        // server daemon that inherited it) would otherwise block a plain ReadFile forever. Poll instead of blocking.
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        char buf[512];
        bool timedOut = false;
        for (;;) {
            DWORD avail = 0;
            if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr)) break;   // pipe closed: child is done
            if (avail) {
                DWORD n = 0;
                if (!ReadFile(rd, buf, static_cast<DWORD>(std::min<size_t>(sizeof buf, avail)), &n, nullptr) || !n) break;
                out.append(buf, n);
                continue;
            }
            if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
                // Exited: one last drain happens on the next loop turn if bytes remain, otherwise stop.
                if (!PeekNamedPipe(rd, nullptr, 0, nullptr, &avail, nullptr) || !avail) break;
                continue;
            }
            if (GetTickCount64() >= deadline) { timedOut = true; break; }
            Sleep(10);
        }
        if (timedOut) TerminateProcess(pi.hProcess, 1);   // never leave a hung adb behind
        WaitForSingleObject(pi.hProcess, 1000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    CloseHandle(rd);
    return out;
}

} // namespace

void AdbBridge::run() {
    // USB mode needs Google's adb. It is not part of the download, so look again every few seconds: putting a platform-tools folder next
    // to the app (or installing adb) then works without restarting the app. The message says exactly what to do.
    fs::path adb = findAdb();
    while (adb.empty() && running()) {
        setStatus("USB mode is off: adb.exe not found. Put Google's platform-tools folder next to this app (platform-tools\\adb.exe), or install adb", false);
        for (int i = 0; i < 25 && running(); ++i) Sleep(200);      // look again every 5 s
        adb = findAdb();
    }
    if (adb.empty()) return;
    const std::wstring q = L"\"" + adb.wstring() + L"\"";
    const std::string port = "tcp:" + std::to_string(kDataPort);
    const std::wstring wport = L"tcp:" + std::to_wstring(kDataPort);

    while (running()) {
        std::istringstream lines(runCapture(q + L" devices"));
        std::string line, ready, waiting;
        while (std::getline(lines, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto tab = line.find('\t');
            if (tab == std::string::npos) continue;
            std::string serial = line.substr(0, tab), state = line.substr(tab + 1);
            if (state == "unauthorized") { waiting = "Accept 'Allow USB debugging' on the phone"; continue; }
            if (state != "device") continue;
            std::wstring ws(serial.begin(), serial.end());
            std::wstring dev = q + L" -s " + ws;
            if (runCapture(dev + L" reverse --list").find(port) == std::string::npos)
                runCapture(dev + L" reverse " + wport + L" " + wport);
            ready = runCapture(dev + L" shell getprop ro.product.model");
            while (!ready.empty() && (ready.back() == '\n' || ready.back() == '\r')) ready.pop_back();
            if (ready.empty()) ready = serial;
        }
        if (!ready.empty()) setStatus("USB link ready: " + ready, true);
        else if (!waiting.empty()) setStatus(waiting, false);
        else setStatus("No phone on USB (enable USB debugging)", false);

        for (int i = 0; i < 15 && running(); ++i) Sleep(200);  // re-check every 3 s
    }
}

} // namespace vs
