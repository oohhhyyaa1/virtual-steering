#include "telemetry/Telemetry.h"
#include "telemetry/Recorder.h"
#include "telemetry/ScsShared.h"
#include "telemetry/Impact.h"
#include "telemetry/IRacing.h"
#include "telemetry/SimConnectFlight.h"

#include "net/Sock.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <thread>
static void Sleep(unsigned ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
#endif

#include <cmath>
#include <cstring>

namespace vs {

namespace {

double nowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

template <class T> T at(const uint8_t* base, size_t off) { T v; std::memcpy(&v, base + off, sizeof v); return v; }

#ifdef _WIN32   // Assetto Corsa and the SCS plugin use Windows shared memory
// ---------- Assetto Corsa: shared memory (Local\acpmf_physics / graphics / static) ----------
// Offsets follow the official SharedMemory.h layout (SPageFilePhysics, SPageFileGraphic, SPageFileStatic).
class AcSharedMemory : public Adapter {
public:
    // The same shared memory pages are used by Assetto Corsa and Assetto Corsa Competizione; the fields read here sit at the same offsets in both
    // (physics up to `abs`, graphics up to iBestTime, static maxRpm / maxFuel), so only the wording differs.
    explicit AcSharedMemory(const char* game = "Assetto Corsa") : game_(game) { state_ = std::string("Waiting for ") + game_; }
    ~AcSharedMemory() override { close(); }
    bool poll(TelemetryFrame& f) override {
        if (!open()) return false;
        int status = at<int>(gfx_, 4);   // 0 off, 1 replay, 2 live, 3 pause
        int packet = at<int>(phys_, 0);
        if (status == 0) { state_ = game_ + " is running, not on track yet"; return false; }
        if (packet == lastPacket_) return false;   // no new physics step
        lastPacket_ = packet;
        state_ = "Receiving";

        f.sessionState = status == 2 ? SsDriving : status == 3 ? SsPaused : SsReplay;
        f.throttle = at<float>(phys_, 4);
        f.brake = at<float>(phys_, 8);
        f.fuelL = at<float>(phys_, 12);
        f.gear = static_cast<int8_t>(at<int>(phys_, 16) - 1);   // AC: 0 R, 1 N, 2 first
        f.rpm = static_cast<float>(at<int>(phys_, 20));
        f.steer = at<float>(phys_, 24);
        f.speedMps = at<float>(phys_, 28) / 3.6f;
        f.impactG = impact_.update(nowSec(), at<float>(phys_, 44), at<float>(phys_, 52));   // accG is already in g
        for (int i = 0; i < 4; ++i) f.tyreTempC[i] = at<float>(phys_, 152 + i * 4);   // tyreCoreTemperature
        int tyresOut = at<int>(phys_, 244);
        int pitLimiter = at<int>(phys_, 248);
        // AC reports how hard the driver aids are working (0..1): the old code never set ABS / TC although it said flags were valid.
        const bool absOn = at<float>(phys_, 252) > 0.05f, tcOn = at<float>(phys_, 204) > 0.05f;
        f.flags = static_cast<uint8_t>((tyresOut >= 2 ? TfOffTrack : 0) | (pitLimiter ? TfPitLimiter : 0) | (absOn ? TfAbs : 0) | (tcOn ? TfTc : 0));
        f.surfaceRumble = tyresOut > 0 ? 0.25f * tyresOut : 0.f;

        f.lap = static_cast<uint16_t>(at<int>(gfx_, 132) + 1);
        f.position = static_cast<uint8_t>(at<int>(gfx_, 136));
        f.lapMs = static_cast<uint32_t>(at<int>(gfx_, 140));
        int last = at<int>(gfx_, 144), best = at<int>(gfx_, 148);
        f.lastLapMs = static_cast<uint32_t>(last);
        f.bestLapMs = static_cast<uint32_t>(best);

        f.maxRpm = static_cast<float>(at<int>(stat_, 412));
        f.fuelCapL = at<float>(stat_, 416);

        f.valid = TvSpeed | TvRpm | TvGear | TvFuel | TvTyreTemp | TvLap | TvLapTime | TvPosition | TvFlags | TvInputs |
                  TvImpact | TvSurface;
        if (f.maxRpm > 0) f.valid |= TvMaxRpm;
        if (f.fuelCapL > 0) f.valid |= TvFuelCap;
        if (last > 0 && last < 0x7fffffff) f.valid |= TvLastLap;
        if (best > 0 && best < 0x7fffffff) f.valid |= TvBestLap;
        return true;
    }
    std::string status() override { return state_; }

private:
    bool open() {
        if (phys_) return true;
        auto map = [](const wchar_t* name, HANDLE& h, const uint8_t*& view) {
            h = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
            if (!h) return false;
            view = static_cast<const uint8_t*>(MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0));
            return view != nullptr;
        };
        if (!map(L"Local\\acpmf_physics", hp_, phys_) || !map(L"Local\\acpmf_graphics", hg_, gfx_) ||
            !map(L"Local\\acpmf_static", hs_, stat_)) {
            close();
            state_ = "Waiting for " + game_ + " (start a session)";
            return false;
        }
        return true;
    }
    void close() {
        for (auto* v : {phys_, gfx_, stat_}) if (v) UnmapViewOfFile(v);
        for (HANDLE h : {hp_, hg_, hs_}) if (h) CloseHandle(h);
        phys_ = gfx_ = stat_ = nullptr;
        hp_ = hg_ = hs_ = nullptr;
    }
    HANDLE hp_ = nullptr, hg_ = nullptr, hs_ = nullptr;
    const uint8_t *phys_ = nullptr, *gfx_ = nullptr, *stat_ = nullptr;
    int lastPacket_ = -1;
    ImpactDetector impact_;
    std::string state_;
    std::string game_;
};

// ---------- iRacing: memory-mapped file Local\IRSDKMemMapFileName (parsing in IRacing.cpp, tested on synthetic memory) ----------
class IRacingAdapter : public Adapter {
public:
    ~IRacingAdapter() override { close(); }
    bool poll(TelemetryFrame& f) override {
        if (!view_ && !open()) return false;
        IrsdkReader::Result r = reader_.read(view_, size_, f, nowSec());
        state_ = reader_.status();
        return r == IrsdkReader::Result::Ok;
    }
    std::string status() override { return state_; }

private:
    bool open() {
        h_ = OpenFileMappingW(FILE_MAP_READ, FALSE, L"Local\\IRSDKMemMapFileName");
        if (!h_) { state_ = "Waiting for iRacing (start a session)"; return false; }
        view_ = static_cast<const uint8_t*>(MapViewOfFile(h_, FILE_MAP_READ, 0, 0, 0));
        MEMORY_BASIC_INFORMATION mbi{};
        if (!view_ || !VirtualQuery(view_, &mbi, sizeof mbi)) { close(); state_ = "Could not read the iRacing memory"; return false; }
        size_ = mbi.RegionSize;
        return true;
    }
    void close() { if (view_) UnmapViewOfFile(view_); if (h_) CloseHandle(h_); view_ = nullptr; h_ = nullptr; size_ = 0; reader_.reset(); }
    HANDLE h_ = nullptr;
    const uint8_t* view_ = nullptr;
    size_t size_ = 0;
    IrsdkReader reader_;
    std::string state_ = "Waiting for iRacing";
};


// ---------- Microsoft Flight Simulator: SimConnect.dll loaded at run time (logic and tests in SimConnectFlight.cpp) ----------
// The structures and call signatures follow the MSFS SDK documentation (SimConnect_Open, _AddToDataDefinition,
// _RequestDataOnSimObject, _GetNextDispatch; SIMCONNECT_RECV and SIMCONNECT_RECV_SIMOBJECT_DATA). The numeric values of the
// enums are not printed in the docs; they follow declaration order from 0. Not tried against the real DLL or simulator.
class SimConnectDll : public SimConnectApi {
public:
    ~SimConnectDll() override { close(); if (dll_) FreeLibrary(dll_); }
    std::string connect() override {
        if (!dll_ && !load()) return "SimConnect.dll not found (it comes with the free MSFS SDK; set its location in Studio > Profiles)";
        HANDLE h = nullptr;
        if (FAILED(open_(&h, "Virtual Steering", nullptr, 0, nullptr, 0)) || !h) return "the simulator is not running";
        h_ = h;
        return "";
    }
    bool define(int, const char* name, const char* units) override {
        // DatumType FLOAT64 = 4, epsilon 0, DatumID SIMCONNECT_UNUSED
        return h_ && SUCCEEDED(add_(h_, kDefineId, name, units, 4, 0.0f, 0xFFFFFFFFu));
    }
    bool requestUserAircraft() override {
        // ObjectID SIMCONNECT_OBJECT_ID_USER = 0, period SIM_FRAME = 3 with interval 1 (every other frame), no flags
        return h_ && SUCCEEDED(req_(h_, kRequestId, kDefineId, 0, 3, 0, 0, 1, 0));
    }
    Msg next(const uint8_t*& data, size_t& n) override {
        if (!h_) return Msg::None;
        void* p = nullptr; DWORD cb = 0;
        if (FAILED(next_(h_, &p, &cb)) || !p || cb < 12) return Msg::None;
        const uint8_t* b = static_cast<const uint8_t*>(p);
        uint32_t id; std::memcpy(&id, b + 8, 4);                     // SIMCONNECT_RECV: dwSize, dwVersion, dwID
        if (id == 3) return Msg::Quit;                               // SIMCONNECT_RECV_ID_QUIT
        if (id != 8 || cb < 40) return Msg::Other;                   // SIMCONNECT_RECV_ID_SIMOBJECT_DATA; the payload (dwData) starts at byte 40
        uint32_t reqId, count; std::memcpy(&reqId, b + 12, 4); std::memcpy(&count, b + 36, 4);
        if (reqId != kRequestId || count != FvCount || cb - 40 < FvCount * sizeof(double)) return Msg::Other;
        data = b + 40; n = cb - 40;
        return Msg::Data;
    }
    void close() override { if (h_ && close_) close_(h_); h_ = nullptr; }

private:
    static constexpr DWORD kDefineId = 1, kRequestId = 1;
    bool load() {
        auto tryLoad = [&](const std::wstring& path) { return LoadLibraryExW(path.c_str(), nullptr, path.empty() ? 0 : LOAD_WITH_ALTERED_SEARCH_PATH); };
        // Order: the path the user set in Studio, the application's own folder (then the system folders), the SDK folders named by the
        // environment, then the default SDK install folders. See simConnectDefaultFolders().
        if (std::string cfg = simConnectPath(); !cfg.empty()) dll_ = tryLoad(std::wstring(cfg.begin(), cfg.end()));
        if (!dll_) dll_ = LoadLibraryW(L"SimConnect.dll");
        for (const wchar_t* env : {L"MSFS_SDK", L"MSFS2024_SDK"}) {
            if (dll_) break;
            wchar_t buf[MAX_PATH]; DWORD n = GetEnvironmentVariableW(env, buf, MAX_PATH);
            if (n > 0 && n < MAX_PATH) dll_ = tryLoad(std::wstring(buf) + L"\\SimConnect SDK\\lib\\SimConnect.dll");
        }
        for (const wchar_t* dir : {L"C:\\MSFS SDK\\SimConnect SDK\\lib\\SimConnect.dll", L"C:\\MSFS 2024 SDK\\SimConnect SDK\\lib\\SimConnect.dll"})
            if (!dll_) dll_ = tryLoad(dir);
        if (!dll_) return false;
        open_ = reinterpret_cast<FnOpen>(GetProcAddress(dll_, "SimConnect_Open"));
        close_ = reinterpret_cast<FnClose>(GetProcAddress(dll_, "SimConnect_Close"));
        add_ = reinterpret_cast<FnAdd>(GetProcAddress(dll_, "SimConnect_AddToDataDefinition"));
        req_ = reinterpret_cast<FnReq>(GetProcAddress(dll_, "SimConnect_RequestDataOnSimObject"));
        next_ = reinterpret_cast<FnNext>(GetProcAddress(dll_, "SimConnect_GetNextDispatch"));
        if (!open_ || !close_ || !add_ || !req_ || !next_) { FreeLibrary(dll_); dll_ = nullptr; return false; }
        return true;
    }
    using FnOpen = HRESULT(WINAPI*)(HANDLE*, LPCSTR, HWND, DWORD, HANDLE, DWORD);
    using FnClose = HRESULT(WINAPI*)(HANDLE);
    using FnAdd = HRESULT(WINAPI*)(HANDLE, DWORD, const char*, const char*, DWORD, float, DWORD);
    using FnReq = HRESULT(WINAPI*)(HANDLE, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
    using FnNext = HRESULT(WINAPI*)(HANDLE, void**, DWORD*);
    HMODULE dll_ = nullptr; HANDLE h_ = nullptr;
    FnOpen open_ = nullptr; FnClose close_ = nullptr; FnAdd add_ = nullptr; FnReq req_ = nullptr; FnNext next_ = nullptr;
};

#endif

// ---------- UDP base: listens on 127.0.0.1/any port, non-blocking ----------
class UdpAdapter : public Adapter {
public:
    explicit UdpAdapter(int port) : port_(port) {
        sock_ = openSocket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<uint16_t>(port));
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        if (sock_ == INVALID_SOCKET || bind(sock_, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
            state_ = "UDP port " + std::to_string(port) + " is busy";
            if (sock_ != INVALID_SOCKET) closesocket(sock_);
            sock_ = INVALID_SOCKET;
            return;
        }
#ifdef _WIN32
        u_long on = 1;
        ioctlsocket(sock_, FIONBIO, &on);
#else
        fcntl(sock_, F_SETFL, fcntl(sock_, F_GETFL, 0) | O_NONBLOCK);
#endif
        state_ = "Listening on UDP " + std::to_string(port) + ", waiting for the game";
    }
    ~UdpAdapter() override { if (sock_ != INVALID_SOCKET) closesocket(sock_); }
    std::string status() override { return state_; }
protected:
    // Newest datagram only (older ones are stale).
    int receive(uint8_t* buf, int cap) {
        if (sock_ == INVALID_SOCKET) return 0;
        int got = 0;
        for (;;) {
            int n = recv(sock_, reinterpret_cast<char*>(buf), cap, 0);
            if (n <= 0) break;
            got = n;
        }
        return got;
    }
    SOCKET sock_ = INVALID_SOCKET;
    int port_;
    std::string state_;
};

// ---------- OutGauge (BeamNG.drive, Live for Speed, others) ----------
class OutGauge : public UdpAdapter {
public:
    using UdpAdapter::UdpAdapter;
    bool poll(TelemetryFrame& f) override {
        uint8_t b[128];
        int n = receive(b, sizeof b);
        if (n < 92) return false;
        state_ = "Receiving OutGauge on UDP " + std::to_string(port_);
        f.sessionState = SsDriving;
        f.gear = static_cast<int8_t>(b[10] - 1);   // 0 R, 1 N, 2 first
        f.speedMps = at<float>(b, 12);
        f.rpm = at<float>(b, 16);
        f.engineTempC = at<float>(b, 24);
        float fuel = at<float>(b, 28);             // 0..1
        f.oilTempC = at<float>(b, 36);
        uint32_t lights = at<uint32_t>(b, 44);
        f.throttle = at<float>(b, 48);
        f.brake = at<float>(b, 52);
        f.flags = static_cast<uint8_t>(((lights & (1u << 10)) ? TfAbs : 0) | ((lights & (1u << 4)) ? TfTc : 0) |
                                       ((lights & (1u << 3)) ? TfPitLimiter : 0));
        f.fuelL = fuel * 100.f;                    // shown as percent: capacity 100
        f.fuelCapL = 100.f;
        if (f.rpm > peakRpm_) peakRpm_ = f.rpm;
        f.maxRpm = peakRpm_ * 1.02f;
        f.valid = TvSpeed | TvRpm | TvGear | TvFuel | TvFuelCap | TvFlags | TvInputs;
        if (peakRpm_ > 2500) f.valid |= TvMaxRpm;
        if (f.engineTempC > 0) f.valid |= TvEngineTemp;
        if (f.oilTempC > 0) f.valid |= TvOilTemp;
        // Only speed is available: a hit is a sudden jump in the acceleration it implies (real elapsed time, not 60 Hz assumed).
        f.impactG = impact_.updateSpeed(nowSec(), f.speedMps);
        f.valid |= TvImpact;
        return true;
    }
private:
    float peakRpm_ = 0;
    ImpactDetector impact_;
};

// ---------- Forza Data Out ("Dash" format; Horizon adds 12 bytes after the sled block) ----------
class ForzaDataOut : public UdpAdapter {
public:
    using UdpAdapter::UdpAdapter;
    bool poll(TelemetryFrame& f) override {
        uint8_t b[512];
        int n = receive(b, sizeof b);
        if (n < 311) return false;
        const size_t d = n == 324 ? 244 : 232;   // where the dash block starts
        state_ = "Receiving Forza Data Out on UDP " + std::to_string(port_);
        bool racing = at<int32_t>(b, 0) != 0;
        f.sessionState = racing ? SsDriving : SsMenu;
        f.maxRpm = at<float>(b, 8);
        f.rpm = at<float>(b, 16);
        f.impactG = impact_.update(nowSec(), at<float>(b, 20) / 9.81f, at<float>(b, 28) / 9.81f);   // m/s^2 -> g
        // surface rumble per wheel (sled 148..163) and "wheel on rumble strip" flags (sled 116..131, int32)
        float rumble = 0;
        bool kerb = false;
        for (int i = 0; i < 4; ++i) { rumble += std::fabs(at<float>(b, 148 + i * 4)); kerb |= at<int32_t>(b, 116 + i * 4) != 0; }
        f.surfaceRumble = std::fmin(1.f, rumble / 4.f);
        if (kerb) f.surfaceRumble = std::fmax(f.surfaceRumble, 0.8f);
        // Combined tyre slip per wheel (sled 180..195): below 1 the tyre grips, above 1 it slides. Only Forza gives a value
        // with a documented meaning; Assetto Corsa's wheelSlip has no stated unit, so AC does not claim slip data.
        float slip = 0;
        for (int i = 0; i < 4; ++i) slip = std::fmax(slip, std::fabs(at<float>(b, 180 + i * 4)));
        f.slip = std::isfinite(slip) ? slip : 0.f;
        f.speedMps = at<float>(b, d + 12);
        for (int i = 0; i < 4; ++i) f.tyreTempC[i] = (at<float>(b, d + 24 + i * 4) - 32.f) * 5.f / 9.f;
        f.fuelL = at<float>(b, d + 44) * 100.f;
        f.fuelCapL = 100.f;
        f.bestLapMs = static_cast<uint32_t>(at<float>(b, d + 52) * 1000);
        f.lastLapMs = static_cast<uint32_t>(at<float>(b, d + 56) * 1000);
        f.lapMs = static_cast<uint32_t>(at<float>(b, d + 60) * 1000);
        f.lap = static_cast<uint16_t>(at<uint16_t>(b, d + 68) + 1);
        f.position = b[d + 70];
        f.throttle = b[d + 71] / 255.f;
        f.brake = b[d + 72] / 255.f;
        uint8_t gear = b[d + 75];
        f.gear = gear == 0 ? -1 : gear > 10 ? 0 : static_cast<int8_t>(gear);
        f.steer = static_cast<int8_t>(b[d + 76]) / 127.f;
        f.valid = TvSpeed | TvRpm | TvGear | TvFuel | TvFuelCap | TvTyreTemp | TvLap | TvLapTime |
                  TvPosition | TvInputs | TvImpact | TvSurface | TvSlip;
        if (f.maxRpm > 0) f.valid |= TvMaxRpm;   // a menu frame has 0: never report an unknown limit as a value
        if (f.lastLapMs > 0) f.valid |= TvLastLap;
        if (f.bestLapMs > 0) f.valid |= TvBestLap;
        return racing;
    }
private:
    ImpactDetector impact_;
};

} // namespace

namespace {

#ifdef _WIN32
// ETS2 / ATS through our own SCS SDK plugin (pc/plugins/scs), which publishes telemetry/ScsShared.h.
class ScsPlugin : public Adapter {
public:
    ~ScsPlugin() override { close(); }
    bool poll(TelemetryFrame& f) override {
        if (!open()) return false;
        scs::Shared c;
        for (int tries = 0;; ++tries) {          // seqlock read: retry if the plugin was mid-write
            uint32_t a = mem_->seq;
            MemoryBarrier();
            std::memcpy(&c, (const void*)mem_, sizeof c);
            MemoryBarrier();
            if (!(a & 1) && a == mem_->seq) break;
            if (tries > 4) return false;
        }
        if (c.magic != scs::kMagic || c.version != scs::kVersion) { state_ = "Plugin version mismatch: reinstall the plugin"; return false; }
        if (c.seq == lastSeq_) {
            if (++idle_ > 60) state_ = "Plugin loaded; waiting for the game (start driving)";
            return false;
        }
        lastSeq_ = c.seq; idle_ = 0;
        if (!c.running) { state_ = "Game paused or in a menu"; }
        else state_ = "Receiving";
        f.sessionState = c.running ? SsDriving : SsPaused;
        f.speedMps = std::fabs(c.speedMps);
        f.rpm = c.rpm;
        f.maxRpm = c.rpmLimit;
        f.gear = static_cast<int8_t>(c.gear < 0 ? -1 : c.gear > 127 ? 127 : c.gear);
        f.fuelL = c.fuelL;
        f.fuelCapL = c.fuelCapL;
        f.engineTempC = c.waterTempC;
        f.oilTempC = c.oilTempC;
        f.throttle = c.throttle; f.brake = c.brake; f.steer = c.steer;
        f.impactG = impact_.update(nowSec(), c.accel[0] / 9.81f, c.accel[2] / 9.81f);
        f.valid = TvSpeed | TvRpm | TvGear | TvFuel | TvEngineTemp | TvOilTemp | TvInputs | TvImpact;
        if (f.maxRpm > 0) f.valid |= TvMaxRpm;
        if (f.fuelCapL > 0) f.valid |= TvFuelCap;
        return true;
    }
    std::string status() override { return state_; }

private:
    bool open() {
        if (mem_) return true;
        h_ = OpenFileMappingW(FILE_MAP_READ, FALSE, scs::kMapName);
        if (h_) mem_ = static_cast<const scs::Shared*>(MapViewOfFile(h_, FILE_MAP_READ, 0, 0, sizeof(scs::Shared)));
        if (!mem_) { close(); state_ = "Waiting for ETS2 / ATS with the Virtual Steering plugin installed"; return false; }
        return true;
    }
    void close() {
        if (mem_) UnmapViewOfFile(mem_);
        if (h_) CloseHandle(h_);
        mem_ = nullptr; h_ = nullptr;
    }
    HANDLE h_ = nullptr;
    const scs::Shared* mem_ = nullptr;
    uint32_t lastSeq_ = 0;
    int idle_ = 0;
    ImpactDetector impact_;
    std::string state_ = "Waiting for ETS2 / ATS with the Virtual Steering plugin installed";
};

#endif
} // namespace

const char* adapterDisplayName(const std::string& t) {
    if (t == "ac_shm") return "Assetto Corsa shared memory";
    if (t == "acc_shm") return "Assetto Corsa Competizione shared memory";
    if (t == "iracing") return "iRacing telemetry";
    if (t == "simconnect") return "Microsoft Flight Simulator (SimConnect)";
    if (t == "outgauge") return "OutGauge UDP";
    if (t == "forza") return "Forza Data Out UDP";
    if (t == "scs") return "SCS plugin (ETS2 / ATS)";
    return "No telemetry";
}

void TelemetryManager::start() {
    running_ = true;
    thread_ = std::thread([this] { run(); });
}

void TelemetryManager::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
}

void TelemetryManager::select(uint8_t gameId, const std::string& type, int port, const std::string& gameName) {
    std::lock_guard lock(mu_);
    gameId_ = gameId;
    gameName_ = gameName;
    wantType_ = type;
    wantPort_ = port;
}

bool TelemetryManager::latest(TelemetryFrame& out, int maxAgeMs) {
    std::lock_guard lock(mu_);
    if (frameAt_ == Clock::time_point{} || Clock::now() - frameAt_ > std::chrono::milliseconds(maxAgeMs)) return false;
    out = frame_;
    return true;
}

AdapterInfo TelemetryManager::info() {
    std::lock_guard lock(mu_);
    AdapterInfo i = info_;
    i.receiving = frameAt_ != Clock::time_point{} && Clock::now() - frameAt_ < std::chrono::seconds(1);
    return i;
}

void TelemetryManager::run() {
    while (running_) {
        std::string type;
        int port;
        uint8_t gameId;
        std::string gameName;
        { std::lock_guard lock(mu_); type = wantType_; port = wantPort_; gameId = gameId_; gameName = gameName_; }

        if (type != haveType_ || port != havePort_) {   // profile changed: swap adapters
            adapter_.reset();
            try {
#ifdef _WIN32
                if (type == "ac_shm") adapter_ = std::make_unique<AcSharedMemory>();
                else if (type == "acc_shm") adapter_ = std::make_unique<AcSharedMemory>("Assetto Corsa Competizione");
                else if (type == "iracing") adapter_ = std::make_unique<IRacingAdapter>();
                else if (type == "scs") adapter_ = std::make_unique<ScsPlugin>();
                else if (type == "simconnect")
                    adapter_ = std::make_unique<SimConnectAdapter>(std::make_unique<SimConnectDll>(), [] { return nowSec(); });
                else
#endif
                if (type == "outgauge") adapter_ = std::make_unique<OutGauge>(port ? port : 4444);
                else if (type == "forza") adapter_ = std::make_unique<ForzaDataOut>(port ? port : 5300);
            } catch (...) { adapter_.reset(); }
            haveType_ = type;
            havePort_ = port;
            std::lock_guard lock(mu_);
            frameAt_ = {};
            seenMask_ = 0;
            info_ = AdapterInfo{type, adapter_ ? adapter_->status() : type == "none" ? "The active profile has no game telemetry" : "Could not start the adapter"};
        }

        bool fresh = false;
        TelemetryFrame f;
        std::string st;
        if (adapter_) {
            // A broken adapter must never take anything else down: contain everything it throws.
            try { fresh = adapter_->poll(f); st = adapter_->status(); }
            catch (...) { st = "Adapter error; retrying"; adapter_.reset(); haveType_.clear(); }
        }
        {
            std::lock_guard lock(mu_);
            if (!st.empty()) info_.state = st;
            if (fresh) {
                f.gameId = gameId;
                frame_ = f;
                frameAt_ = Clock::now();
                seenMask_ |= f.valid;
                ++count_;
            }
            if (fresh && recorder_) recorder_->feed(f, gameName.empty() ? adapterDisplayName(type) : gameName);   // queue only: file writes are on the recorder's own thread
            double secs = std::chrono::duration<double>(Clock::now() - rateStart_).count();
            if (secs >= 1) { info_.rateHz = count_ / secs; count_ = 0; rateStart_ = Clock::now(); }
            info_.validMask = seenMask_;
        }
        if (recorder_) recorder_->tick();
        Sleep(fresh ? 5 : 15);
    }
    adapter_.reset();
}

} // namespace vs
