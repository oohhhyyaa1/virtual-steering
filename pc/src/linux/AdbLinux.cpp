// Linux: keeps `adb reverse tcp:28777 tcp:28777` set up for every USB phone, like net/Adb.cpp does on Windows.
#include "net/Servers.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <thread>

namespace vs {

namespace {

std::string findAdb() {
    namespace fs = std::filesystem;
    // Next to the app first (platform-tools folder), then the Android SDK, then PATH.
    std::error_code ec;
    fs::path self = fs::read_symlink("/proc/self/exe", ec).parent_path();
    for (auto rel : {"platform-tools/adb", "tools/platform-tools/adb"})
        if (!self.empty() && fs::exists(self / rel)) return (self / rel).string();
    if (const char* home = std::getenv("HOME")) {
        fs::path p = fs::path(home) / "Android/Sdk/platform-tools/adb";
        if (fs::exists(p)) return p.string();
    }
    if (std::system("command -v adb >/dev/null 2>&1") == 0) return "adb";
    return "";
}

// Runs `sh -c cmd` and returns stdout. The deadline covers reading as well as waiting (popen+fgets would block forever on
// a child that hangs with the pipe open); on timeout the whole process group is killed and reaped.
std::string runCapture(const std::string& cmd, int timeoutMs = 5000) {
    std::string out;
    int fds[2];
    if (pipe(fds) != 0) return out;
    pid_t pid = fork();
    if (pid < 0) { close(fds[0]); close(fds[1]); return out; }
    if (pid == 0) {
        setsid();                                   // own process group so a timeout can kill adb and its helpers
        dup2(fds[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) { dup2(devnull, STDERR_FILENO); dup2(devnull, STDIN_FILENO); }
        close(fds[0]); close(fds[1]);
        execl("/bin/sh", "sh", "-c", cmd.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    close(fds[1]);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    bool timedOut = false;
    char buf[512];
    for (;;) {
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) { timedOut = true; break; }
        pollfd p{fds[0], POLLIN, 0};
        int r = poll(&p, 1, static_cast<int>(left));
        if (r < 0) { if (errno == EINTR) continue; break; }
        if (r == 0) { timedOut = true; break; }
        ssize_t n = read(fds[0], buf, sizeof buf);
        if (n > 0) out.append(buf, static_cast<size_t>(n));
        else if (n == 0 || errno != EINTR) break;     // EOF: child closed its end
    }
    close(fds[0]);
    if (timedOut) kill(-pid, SIGKILL);
    int status = 0;
    if (!timedOut) {
        // EOF came; the child is normally gone. If it lingers, kill only that process (not the group: the adb
        // server it may have started must keep running).
        for (int i = 0; i < 100 && waitpid(pid, &status, WNOHANG) == 0; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (waitpid(pid, &status, WNOHANG) == 0) kill(pid, SIGKILL);
    }
    waitpid(pid, &status, 0);                         // always reap: no zombies
    return out;
}

} // namespace

void AdbBridge::run() {
    // adb is not part of the download: look again every few seconds, so installing it later works without restarting the app.
    std::string adb = findAdb();
    while (adb.empty() && running()) {
        setStatus("USB mode is off: adb not found. Install android-tools (the adb package), then it starts by itself", false);
        for (int i = 0; i < 25 && running(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        adb = findAdb();
    }
    if (adb.empty()) return;
    const std::string q = "'" + adb + "'";
    const std::string port = "tcp:" + std::to_string(kDataPort);
    while (running()) {
        std::istringstream lines(runCapture(q + " devices"));
        std::string line, ready, waiting;
        while (std::getline(lines, line)) {
            auto tab = line.find('\t');
            if (tab == std::string::npos) continue;
            std::string serial = line.substr(0, tab), state = line.substr(tab + 1);
            if (state == "unauthorized") { waiting = "Accept 'Allow USB debugging' on the phone"; continue; }
            if (state != "device") continue;
            if (serial.find_first_of("'\"$`\\ ") != std::string::npos) continue;   // never pass odd text to the shell
            std::string dev = q + " -s " + serial;
            if (runCapture(dev + " reverse --list").find(port) == std::string::npos)
                runCapture(dev + " reverse " + port + " " + port);
            ready = runCapture(dev + " shell getprop ro.product.model");
            while (!ready.empty() && (ready.back() == '\n' || ready.back() == '\r')) ready.pop_back();
            if (ready.empty()) ready = serial;
        }
        if (!ready.empty()) setStatus("USB link ready: " + ready, true);
        else if (!waiting.empty()) setStatus(waiting, false);
        else setStatus("No phone on USB (enable USB debugging)", false);
        for (int i = 0; i < 15 && running(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
}

} // namespace vs
