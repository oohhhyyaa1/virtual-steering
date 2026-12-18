#pragma once
// Screenshot of the primary monitor, requested from the phone. Saved as JPEG in Pictures\Virtual Steering and
// returned as bytes so it can be streamed to the phone.
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace vs {

// Captures, saves and encodes. Returns false on failure. maxWidth limits the size sent to the phone.
bool captureScreenshot(std::vector<uint8_t>& jpeg, std::string& fileName, std::wstring& savedPath, int maxWidth = 1920);

// Runs one capture at a time off the UI thread. Owned, not detached: the destructor waits for a running capture, so the
// job can never touch objects (hub, activity log) that are already gone at shutdown. Declare it after those objects.
class ShotWorker {
public:
    ~ShotWorker() { if (t_.joinable()) t_.join(); }
    bool busy() const { return busy_; }
    // False if a capture is still running (leave the request pending and try again later).
    bool start(std::function<void()> job) {
        if (busy_) return false;
        if (t_.joinable()) t_.join();   // the previous job has finished: reap it
        busy_ = true;
        t_ = std::thread([this, job = std::move(job)] { job(); busy_ = false; });
        return true;
    }
private:
    std::thread t_;
    std::atomic<bool> busy_{false};
};

} // namespace vs
