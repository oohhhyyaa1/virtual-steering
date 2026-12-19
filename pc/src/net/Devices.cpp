#include "net/Devices.h"

#include <fstream>
#include <sstream>

namespace vs {

const char* roleName(DeviceRole r) {
    switch (r) { case DeviceRole::Main: return "Main controller"; case DeviceRole::Panel: return "Button panel"; case DeviceRole::Dashboard: return "Dashboard";
                 case DeviceRole::Head: return "Head tracking"; default: return "Not assigned"; }
}

// ---------------------------------------------------------------- registry
void DeviceRegistry::load(const std::filesystem::path& file) {
    std::lock_guard l(mu_);
    file_ = file;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("enabled=", 0) == 0) { enabled_ = line.substr(8) == "1"; continue; }
        if (line.rfind("role ", 0) != 0) continue;
        auto eq = line.find('=', 5); if (eq == std::string::npos) continue;
        std::string id = line.substr(5, eq - 5);
        std::istringstream rest(line.substr(eq + 1)); int r = -1; uint32_t mask = kAllPanelButtons; rest >> r >> mask;
        if (id.empty() || id.size() > 100 || r < 1 || r > 4 || roles_.size() >= 64) continue;
        roles_[id] = {static_cast<DeviceRole>(r), mask & kAllPanelButtons};
    }
}

void DeviceRegistry::saveLocked() {
    if (file_.empty()) return;
    std::ofstream out(file_, std::ios::trunc);
    if (!out) return;
    out << "enabled=" << (enabled_ ? 1 : 0) << "\n";
    for (auto& [id, e] : roles_) out << "role " << id << "=" << int(e.role) << " " << e.mask << "\n";
}

void DeviceRegistry::setEnabled(bool on) { std::lock_guard l(mu_); enabled_ = on; saveLocked(); }

void DeviceRegistry::assign(const std::string& id, DeviceRole r, uint32_t mask) {
    std::lock_guard l(mu_);
    if (id.empty() || id.size() > 100 || id.find('\n') != std::string::npos || id.find('=') != std::string::npos) return;
    if (r == DeviceRole::Unassigned) roles_.erase(id);
    else if (roles_.size() < 64 || roles_.count(id)) roles_[id] = {r, mask & kAllPanelButtons};
    saveLocked();
}

void DeviceRegistry::forget(const std::string& id) { std::lock_guard l(mu_); roles_.erase(id); saveLocked(); }

DeviceRole DeviceRegistry::roleOf(const std::string& id, uint32_t* mask) const {
    std::lock_guard l(mu_);
    auto it = roles_.find(id);
    if (it == roles_.end()) { if (mask) *mask = kAllPanelButtons; return DeviceRole::Unassigned; }
    if (mask) *mask = it->second.mask;
    return it->second.role;
}

} // namespace vs
