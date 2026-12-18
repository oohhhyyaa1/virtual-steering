#pragma once
// Asks GitHub once a day whether a newer release exists. It only reads the version number; the user decides to
// download. Off switch: Settings, or the file "no-update-check" in the config folder.
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace vs {

/** "v1.3.10" > "1.3.4". Anything that isn't a version counts as not newer. */
bool newerVersion(const std::string& candidate, const std::string& current);

class UpdateCheck {
public:
    ~UpdateCheck() { stop(); }
    void start(const std::string& currentVersion);
    void stop();
    std::string available();             // "1.3.5", or "" when this is the newest (or not known yet)
    std::string status();                // for the Settings page
    static bool enabled();
    void setEnabled(bool on);

    static constexpr const char* kReleasePage = "https://github.com/oohhhyyaa1/virtual-steering/releases/latest";

private:
    void run();
    std::string current_, latest_, status_;
    std::mutex mu_;
    std::thread thread_;
    std::atomic<bool> running_{false}, now_{false};
};

} // namespace vs
