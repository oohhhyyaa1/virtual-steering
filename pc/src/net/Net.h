#pragma once
// Shared networking helpers and a small base class for background listener threads.
#include "InputState.h"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vs {

class Hub;

bool winsockInit();
std::vector<std::string> localIPv4Addresses();
std::string hostName();

// Splits a byte stream (TCP / Bluetooth) into packets, resyncing on the magic bytes.
class StreamDecoder {
public:
    void feed(const uint8_t* data, size_t len, const std::function<void(const Packet&)>& onPacket);
    void reset() { buf_.clear(); }
private:
    std::vector<uint8_t> buf_;
};

class Worker {
public:
    virtual ~Worker() = default;
    void start(InputState& state, Hub& hub);
    void stop();
    std::string status();
    bool ok() const { return ok_; }

protected:
    virtual void run() = 0;
    virtual void interrupt() {}  // unblock run(), e.g. close sockets
    void setStatus(std::string text, bool ok);
    bool running() const { return running_; }
    InputState* state_ = nullptr;
    Hub* hub_ = nullptr;

private:
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> ok_{false};
    std::mutex mu_;
    std::string status_ = "starting";
};

// Paces PC -> phone feedback (rumble + lag echo) to ~25 Hz.
class FeedbackClock {
public:
    bool due() {
        auto now = std::chrono::steady_clock::now();
        if (now < next_) return false;
        next_ = now + std::chrono::milliseconds(40);
        return true;
    }
private:
    std::chrono::steady_clock::time_point next_{};
};

// Waits up to timeoutMs for a socket to become readable. Returns >0 readable, 0 timeout, <0 error.
int waitReadable(uintptr_t sock, int timeoutMs);

// Puts a stream socket in non-blocking mode, so feedback sends never stall the read loop.
void setNonBlocking(uintptr_t sock);
// Sends without blocking. A full buffer just drops this feedback packet; false only on a real error.
bool trySend(uintptr_t sock, const void* data, int len);

} // namespace vs
