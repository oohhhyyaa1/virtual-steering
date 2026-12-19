#include "telemetry/Recorder.h"
#include "Version.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace vs {
namespace {

constexpr char kMagic[4] = {'V', 'S', 'T', 'R'};
constexpr char kEnd[4] = {'V', 'E', 'N', 'D'};
constexpr size_t kTrailer = 20;                 // "VEND", samples u32, dropped u32, duration u32, validMask u32
constexpr uint32_t kMaxMeta = 4096;

template <class T> void put(uint8_t* b, size_t& o, T v) { std::memcpy(b + o, &v, sizeof v); o += sizeof v; }
template <class T> T get(const uint8_t* b, size_t& o) { T v; std::memcpy(&v, b + o, sizeof v); o += sizeof v; return v; }

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += static_cast<char>(c); }
        else if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += static_cast<char>(c);
    }
    return o;
}

// Reads "key":"value" or "key":number out of our own metadata (written by metaJson). Anything odd gives an empty result.
std::string metaString(const std::string& m, const std::string& key) {
    const std::string k = "\"" + key + "\":\"";
    auto p = m.find(k);
    if (p == std::string::npos) return {};
    std::string out;
    for (size_t i = p + k.size(); i < m.size(); ++i) {
        if (m[i] == '\\' && i + 1 < m.size()) { out += m[++i]; continue; }
        if (m[i] == '"') break;
        out += m[i];
    }
    return out;
}
uint64_t metaNumber(const std::string& m, const std::string& key) {
    const std::string k = "\"" + key + "\":";
    auto p = m.find(k);
    if (p == std::string::npos) return 0;
    return std::strtoull(m.c_str() + p + k.size(), nullptr, 10);
}

std::string isoNow(uint64_t* unixMs) {
    auto now = std::chrono::system_clock::now();
    if (unixMs) *unixMs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char b[32]; std::strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &tm);
    return b;
}

std::string safeFileName(const std::string& s) {
    std::string o;
    for (char c : s) o += (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') ? c : '_';
    return o.empty() ? "game" : o;
}

std::string metaJson(const std::string& game, uint8_t gameId, const std::string& iso, uint64_t unixMs) {
    std::ostringstream o;
    o << "{\"app\":\"" VS_VERSION "\",\"game\":\"" << jsonEscape(game) << "\",\"gameId\":" << int(gameId)
      << ",\"start\":\"" << iso << "\",\"startUnixMs\":" << unixMs << "}";
    return o.str();
}

fs::path namePath(const fs::path& f) { fs::path p = f; p += ".name"; return p; }

} // namespace

// ---------------------------------------------------------------- records
namespace sessions {

void encode(const Sample& s, uint8_t out[kRecordSize]) {
    std::memset(out, 0, kRecordSize);
    size_t o = 0; const TelemetryFrame& f = s.f;
    put<uint32_t>(out, o, s.tMs); put<uint32_t>(out, o, f.valid);
    put<uint8_t>(out, o, f.sessionState); put<int8_t>(out, o, f.gear); put<uint8_t>(out, o, f.flags); put<uint8_t>(out, o, f.position);
    put<float>(out, o, f.speedMps); put<float>(out, o, f.rpm); put<float>(out, o, f.maxRpm);
    put<float>(out, o, f.fuelL); put<float>(out, o, f.fuelCapL); put<float>(out, o, f.engineTempC); put<float>(out, o, f.oilTempC);
    for (float t : f.tyreTempC) put<float>(out, o, t);
    put<uint16_t>(out, o, f.lap); put<uint16_t>(out, o, 0);
    put<uint32_t>(out, o, f.lapMs); put<uint32_t>(out, o, f.lastLapMs); put<uint32_t>(out, o, f.bestLapMs);
    put<float>(out, o, f.throttle); put<float>(out, o, f.brake); put<float>(out, o, f.steer);
    put<float>(out, o, f.slip); put<float>(out, o, f.surfaceRumble); put<float>(out, o, f.impactG);
}

void decode(const uint8_t in[kRecordSize], Sample& s) {
    size_t o = 0; TelemetryFrame& f = s.f; f = TelemetryFrame{};
    s.tMs = get<uint32_t>(in, o); f.valid = get<uint32_t>(in, o);
    f.sessionState = get<uint8_t>(in, o); f.gear = get<int8_t>(in, o); f.flags = get<uint8_t>(in, o); f.position = get<uint8_t>(in, o);
    f.speedMps = get<float>(in, o); f.rpm = get<float>(in, o); f.maxRpm = get<float>(in, o);
    f.fuelL = get<float>(in, o); f.fuelCapL = get<float>(in, o); f.engineTempC = get<float>(in, o); f.oilTempC = get<float>(in, o);
    for (float& t : f.tyreTempC) t = get<float>(in, o);
    f.lap = get<uint16_t>(in, o); (void)get<uint16_t>(in, o);
    f.lapMs = get<uint32_t>(in, o); f.lastLapMs = get<uint32_t>(in, o); f.bestLapMs = get<uint32_t>(in, o);
    f.throttle = get<float>(in, o); f.brake = get<float>(in, o); f.steer = get<float>(in, o);
    f.slip = get<float>(in, o); f.surfaceRumble = get<float>(in, o); f.impactG = get<float>(in, o);
}

void encodeFull(const Sample& s, uint8_t out[kRecordSizeWrite]) {
    encode(s, out);
    std::memset(out + kRecordSize, 0, kFlightTail);
    size_t o = kRecordSize; const TelemetryFrame& f = s.f;
    put<float>(out, o, f.airspeedMps); put<float>(out, o, f.altitudeM); put<float>(out, o, f.vsiMps); put<float>(out, o, f.headingDeg);
    put<float>(out, o, f.pitchDeg); put<float>(out, o, f.bankDeg); put<float>(out, o, f.gForce); put<float>(out, o, f.flaps);
    put<uint8_t>(out, o, f.gearDown);
}

void decodeFull(const uint8_t* in, uint16_t recordSize, Sample& s) {
    decode(in, s);
    if (recordSize < kRecordSizeWrite) { s.f.valid &= ~TvFlightMask; return; }     // an old file: no flight values to trust
    size_t o = kRecordSize; TelemetryFrame& f = s.f;
    f.airspeedMps = get<float>(in, o); f.altitudeM = get<float>(in, o); f.vsiMps = get<float>(in, o); f.headingDeg = get<float>(in, o);
    f.pitchDeg = get<float>(in, o); f.bankDeg = get<float>(in, o); f.gForce = get<float>(in, o); f.flaps = get<float>(in, o);
    f.gearDown = get<uint8_t>(in, o);
}

namespace {

// Reads the header. On success `dataStart` is where records begin.
bool readHeader(std::FILE* fp, SessionInfo& info, uint16_t& recSize, long& dataStart) {
    uint8_t h[12];
    if (std::fread(h, 1, sizeof h, fp) != sizeof h || std::memcmp(h, kMagic, 4) != 0) { info.error = "not a Virtual Steering recording"; return false; }
    size_t o = 4; uint16_t ver = get<uint16_t>(h, o); recSize = get<uint16_t>(h, o); uint32_t metaLen = get<uint32_t>(h, o);
    if (ver == 0 || ver > kVersion) { info.error = "made by a newer app (format " + std::to_string(ver) + ")"; return false; }
    if (recSize < kRecordSize || recSize > 1024) { info.error = "unsupported record size"; return false; }
    if (metaLen > kMaxMeta) { info.error = "damaged header"; return false; }
    std::string meta(metaLen, '\0');
    if (metaLen && std::fread(meta.data(), 1, metaLen, fp) != metaLen) { info.error = "damaged header"; return false; }
    info.game = metaString(meta, "game"); info.gameId = static_cast<uint8_t>(metaNumber(meta, "gameId"));
    info.startIso = metaString(meta, "start"); info.startUnixMs = metaNumber(meta, "startUnixMs");
    dataStart = static_cast<long>(sizeof h + metaLen);
    return true;
}

} // namespace

bool load(const fs::path& file, SessionInfo& info, std::vector<Sample>& out) {
    info = SessionInfo{}; out.clear(); info.path = file;
    std::error_code ec; info.bytes = fs::file_size(file, ec);
    if (ec) { info.error = "cannot read the file"; return false; }
    if (info.bytes > kMaxLoadBytes) { info.error = "file too large to open"; return false; }
    std::FILE* fp = std::fopen(file.string().c_str(), "rb");
    if (!fp) { info.error = "cannot open the file"; return false; }
    uint16_t rs = 0; long start = 0;
    if (!readHeader(fp, info, rs, start)) { std::fclose(fp); return false; }
    // name: the user's rename (sidecar), else game + start time
    { std::ifstream nf(namePath(file)); std::string n; if (nf && std::getline(nf, n) && !n.empty()) info.name = n.substr(0, 80); }
    if (info.name.empty()) info.name = (info.game.empty() ? "Session" : info.game) + (info.startIso.empty() ? "" : " " + info.startIso);
    const uint64_t body = info.bytes > static_cast<uint64_t>(start) ? info.bytes - start : 0;
    // End marker present when the last 16 bytes say so and what precedes is a whole number of records.
    bool trailer = false; uint32_t tSamples = 0, tDropped = 0, tDur = 0, tMask = 0;
    if (body >= kTrailer && (body - kTrailer) % rs == 0) {
        uint8_t t[kTrailer]; std::fseek(fp, static_cast<long>(info.bytes - kTrailer), SEEK_SET);
        if (std::fread(t, 1, kTrailer, fp) == kTrailer && std::memcmp(t, kEnd, 4) == 0) {
            size_t o = 4; tSamples = get<uint32_t>(t, o); tDropped = get<uint32_t>(t, o); tDur = get<uint32_t>(t, o); tMask = get<uint32_t>(t, o); trailer = true;
        }
    }
    const uint64_t dataBytes = trailer ? body - kTrailer : body;
    const uint64_t n = dataBytes / rs;                           // a partial last record is ignored
    std::fseek(fp, start, SEEK_SET);
    out.reserve(static_cast<size_t>(std::min<uint64_t>(n, 5000000)));
    std::vector<uint8_t> rec(rs);
    uint32_t lastT = 0; bool ordered = true;
    for (uint64_t i = 0; i < n; ++i) {
        if (std::fread(rec.data(), 1, rs, fp) != rs) break;
        Sample s; decodeFull(rec.data(), rs, s);
        if (i > 0 && s.tMs < lastT) ordered = false;
        lastT = s.tMs; info.validMask |= s.f.valid;
        out.push_back(s);
    }
    std::fclose(fp);
    info.samples = static_cast<uint32_t>(out.size());
    info.durationMs = trailer ? tDur : (out.empty() ? 0 : out.back().tMs);
    info.dropped = trailer ? tDropped : 0;
    info.complete = trailer && tSamples == info.samples && ordered;
    if (trailer && tSamples != info.samples) info.error = "damaged: sample count does not match";
    if (!ordered) info.error = "damaged: timestamps go backwards";
    return true;
}

SessionInfo inspect(const fs::path& file) { SessionInfo i; std::vector<Sample> v; load(file, i, v); return i; }

// The library list must stay fast with many large files: a cleanly closed recording is described by its header and end marker
// alone (nothing is read into memory). Only a recording without an end marker is read in full to see what survived.
SessionInfo quickInfo(const fs::path& file) {
    SessionInfo info; info.path = file;
    std::error_code ec; info.bytes = fs::file_size(file, ec);
    std::FILE* fp = ec ? nullptr : std::fopen(file.string().c_str(), "rb");
    if (!fp) { info.error = "cannot open the file"; return info; }
    uint16_t rs = 0; long start = 0;
    if (!readHeader(fp, info, rs, start)) { std::fclose(fp); return info; }
    const uint64_t body = info.bytes > static_cast<uint64_t>(start) ? info.bytes - start : 0;
    bool ok = false;
    if (body >= kTrailer && (body - kTrailer) % rs == 0) {
        uint8_t t[kTrailer]; std::fseek(fp, static_cast<long>(info.bytes - kTrailer), SEEK_SET);
        if (std::fread(t, 1, kTrailer, fp) == kTrailer && std::memcmp(t, kEnd, 4) == 0) {
            size_t o = 4; const uint32_t n = get<uint32_t>(t, o); info.dropped = get<uint32_t>(t, o); info.durationMs = get<uint32_t>(t, o); info.validMask = get<uint32_t>(t, o);
            info.samples = n; ok = (body - kTrailer) / rs == n;
        }
    }
    std::fclose(fp);
    if (!ok) return inspect(file);                         // interrupted or damaged: look at what is really in it
    info.complete = true;
    { std::ifstream nf(namePath(file)); std::string n; if (nf && std::getline(nf, n) && !n.empty()) info.name = n.substr(0, 80); }
    if (info.name.empty()) info.name = (info.game.empty() ? "Session" : info.game) + (info.startIso.empty() ? "" : " " + info.startIso);
    return info;
}

std::vector<SessionInfo> list(const fs::path& dir) {
    std::vector<SessionInfo> out;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (e.path().extension() != ".vsr") continue;
        out.push_back(quickInfo(e.path()));
    }
    std::sort(out.begin(), out.end(), [](const SessionInfo& a, const SessionInfo& b) { return a.startUnixMs > b.startUnixMs; });
    return out;
}

bool rename(const fs::path& file, const std::string& newName) {
    std::string n = newName.substr(0, 80);
    for (char& c : n) if (c == '\n' || c == '\r') c = ' ';
    std::ofstream f(namePath(file), std::ios::trunc);
    if (!f) return false;
    f << n << "\n";
    return static_cast<bool>(f);
}

bool remove(const fs::path& file) {
    std::error_code ec;
    bool ok = fs::remove(file, ec) && !ec;
    fs::remove(namePath(file), ec);
    return ok;
}

bool exportCsv(const fs::path& file, const fs::path& csv, std::string& err) {
    SessionInfo info; std::vector<Sample> v;
    if (!load(file, info, v)) { err = info.error; return false; }
    std::ofstream o(csv, std::ios::trunc);
    if (!o) { err = "cannot write " + csv.string(); return false; }
    o << "# " << info.name << " | game=" << info.game << " | start=" << info.startIso << " | samples=" << info.samples
      << " | dropped=" << info.dropped << " | " << (info.complete ? "complete" : "INCOMPLETE") << "\n";
    o << "time_s,session_state,speed_mps,rpm,max_rpm,gear,fuel_l,fuel_capacity_l,engine_temp_c,oil_temp_c,tyre_fl_c,tyre_fr_c,tyre_rl_c,tyre_rr_c,"
         "lap,lap_time_ms,last_lap_ms,best_lap_ms,position,throttle,brake,steer,abs,traction_control,pit_limiter,off_track";
    // Flight columns only when the recording has flight data, so a driving CSV keeps exactly its old columns.
    bool flight = false; for (const Sample& s : v) if (s.f.valid & TvFlightMask) { flight = true; break; }
    o << (flight ? ",airspeed_mps,altitude_m,vertical_speed_mps,heading_deg,pitch_deg,bank_deg,g_force,flaps,gear_down\n" : "\n");
    auto cell = [&](bool valid, float x) { if (valid && std::isfinite(x)) { char b[32]; std::snprintf(b, sizeof b, "%.6g", x); o << b; } o << ','; };
    for (const Sample& s : v) {
        const TelemetryFrame& f = s.f; const uint32_t m = f.valid;
        char t[32]; std::snprintf(t, sizeof t, "%.3f", s.tMs / 1000.0); o << t << ',' << int(f.sessionState) << ',';
        cell(m & TvSpeed, f.speedMps); cell(m & TvRpm, f.rpm); cell(m & TvMaxRpm, f.maxRpm);
        if (m & TvGear) o << int(f.gear); o << ',';
        cell(m & TvFuel, f.fuelL); cell(m & TvFuelCap, f.fuelCapL); cell(m & TvEngineTemp, f.engineTempC); cell(m & TvOilTemp, f.oilTempC);
        for (int i = 0; i < 4; ++i) cell(m & TvTyreTemp, f.tyreTempC[i]);
        if (m & TvLap) o << f.lap; o << ',';
        if (m & TvLapTime) o << f.lapMs; o << ',';
        if (m & TvLastLap) o << f.lastLapMs; o << ',';
        if (m & TvBestLap) o << f.bestLapMs; o << ',';
        if ((m & TvPosition) && f.position > 0) o << int(f.position); o << ',';
        cell(m & TvInputs, f.throttle); cell(m & TvInputs, f.brake); cell(m & TvInputs, f.steer);
        for (int b : {TfAbs, TfTc, TfPitLimiter, TfOffTrack}) { if (m & TvFlags) o << ((f.flags & b) ? 1 : 0); o << ((b == TfOffTrack && !flight) ? '\n' : ','); }
        if (flight) {
            cell(m & TvAirspeed, f.airspeedMps); cell(m & TvAltitude, f.altitudeM); cell(m & TvVsi, f.vsiMps); cell(m & TvHeading, f.headingDeg);
            cell(m & TvPitch, f.pitchDeg); cell(m & TvBank, f.bankDeg); cell(m & TvGForce, f.gForce); cell(m & TvFlaps, f.flaps);
            if (m & TvGearDown) o << int(f.gearDown); o << '\n';
        }
    }
    if (!o) { err = "disk error while writing the CSV"; return false; }
    return true;
}

} // namespace sessions

// ---------------------------------------------------------------- recorder
void SessionRecorder::setFolder(const fs::path& dir) {
    std::error_code ec; fs::create_directories(dir, ec);
    std::lock_guard l(mu_); dir_ = dir;
    std::ifstream c(dir / "recording.cfg"); std::string line;
    while (std::getline(c, line)) if (line == "auto=1") auto_ = true;
}

void SessionRecorder::setAuto(bool on) {
    auto_ = on;
    fs::path d; { std::lock_guard l(mu_); d = dir_; }
    if (d.empty()) return;
    std::ofstream c(d / "recording.cfg", std::ios::trunc); c << "auto=" << (on ? 1 : 0) << "\n";
}

bool SessionRecorder::start(const std::string& game, uint8_t gameId, std::string& err, bool automatic) {
    if (running_) return true;
    {
        std::lock_guard l(mu_);
        if (dir_.empty()) { err = "no recordings folder"; return false; }
        uint64_t unixMs; std::string iso = isoNow(&unixMs);
        std::string stamp = iso; for (char& c : stamp) if (c == ' ' || c == ':') c = (c == ' ' ? '_' : '-');
        file_ = dir_ / (safeFileName(game) + "_" + stamp + ".vsr");
        fp_ = std::fopen(file_.string().c_str(), "wb");
        if (!fp_) { err = "cannot create " + file_.string() + " (is the folder writable?)"; error_ = err; return false; }
        std::string meta = metaJson(game, gameId, iso, unixMs);
        uint8_t h[12]; std::memcpy(h, kMagic, 4); size_t o = 4;
        put<uint16_t>(h, o, sessions::kVersion); put<uint16_t>(h, o, sessions::kRecordSizeWrite); put<uint32_t>(h, o, static_cast<uint32_t>(meta.size()));
        if (std::fwrite(h, 1, sizeof h, fp_) != sizeof h || std::fwrite(meta.data(), 1, meta.size(), fp_) != meta.size() || std::fflush(fp_) != 0) {
            err = "cannot write to " + file_.string() + " (disk full?)"; error_ = err; std::fclose(fp_); fp_ = nullptr; return false;
        }
        game_ = game; gameId_ = gameId; error_.clear(); q_.clear();
        written_ = 0; dropped_ = 0; lastT_ = 0; validMask_ = 0; autoStarted_ = automatic;
        t0_ = std::chrono::steady_clock::now(); lastDriving_ = t0_;
        stopping_ = false; running_ = true;
    }
    th_ = std::thread([this] { writerLoop(); });
    return true;
}

void SessionRecorder::stop() {
    if (!running_ && !th_.joinable()) return;
    { std::lock_guard l(mu_); stopping_ = true; }
    writerPaused_ = false;
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    running_ = false;
}

SessionRecorder::Status SessionRecorder::status() const {
    Status s; std::lock_guard l(mu_);
    s.recording = running_; s.autoStarted = autoStarted_; s.samples = written_; s.dropped = dropped_; s.file = file_.filename().string(); s.error = error_; s.game = game_;
    s.durationMs = running_ ? static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0_).count()) : lastT_.load();
    return s;
}

bool SessionRecorder::submit(const TelemetryFrame& f, uint32_t tMs) {
    std::lock_guard l(mu_);
    if (!running_ || stopping_) return false;
    if (q_.size() >= kQueueCap) { ++dropped_; return false; }   // never grow without bound; the loss is counted and saved
    q_.push_back({tMs, f});
    cv_.notify_one();
    return true;
}

void SessionRecorder::tick() {
    if (!running_) return;
    const auto now = std::chrono::steady_clock::now();
    if (autoStarted_ && now - lastDriving_ > autoStopAfter_) stop();
}

void SessionRecorder::feed(const TelemetryFrame& f, const std::string& game) {
    const auto now = std::chrono::steady_clock::now();
    const bool driving = f.sessionState == SsDriving;
    if (!running_) {
        if (!auto_ || !driving) return;
        std::string err;
        if (!start(game, f.gameId, err, true)) return;   // the error stays visible in status()
    }
    if (driving) lastDriving_ = now;
    // An automatic recording ends when driving has stopped for 10 s (menu, session over, game closed). While paused or in a
    // replay no samples are written, but a manual recording stays open.
    if (autoStarted_ && now - lastDriving_ > autoStopAfter_) { stop(); return; }
    // `now` was taken before an automatic start(), which sets t0_ a moment later: never let that make the first timestamp negative.
    const auto ms = std::max<long long>(0, std::chrono::duration_cast<std::chrono::milliseconds>(now - t0_).count());
    if (ms > kMaxRecordingMs) { stop(); return; }
    if (!driving || !(f.valid)) return;
    submit(f, static_cast<uint32_t>(ms));
}

void SessionRecorder::writerLoop() {
    std::vector<Sample> batch;
    uint8_t rec[sessions::kRecordSizeWrite];
    bool failed = false;
    auto fail = [&](const char* why) { failed = true; std::lock_guard l(mu_); error_ = why; };
    for (;;) {
        {
            std::unique_lock l(mu_);
            cv_.wait(l, [&] { return stopping_ || (!q_.empty() && !writerPaused_); });
            if (q_.empty()) { if (stopping_) break; continue; }
            if (writerPaused_ && !stopping_) continue;
            batch.assign(q_.begin(), q_.end()); q_.clear();
        }
        for (const Sample& s : batch) {
            if (failed) { ++dropped_; continue; }
            sessions::encodeFull(s, rec);
            if (std::fwrite(rec, 1, sizeof rec, fp_) != sizeof rec) { ++dropped_; fail("write failed (disk full or removed): the recording is incomplete"); continue; }
            lastT_ = s.tMs; ++written_; validMask_ |= s.f.valid;
        }
        if (!failed && std::fflush(fp_) != 0) fail("write failed (disk full or removed): the recording is incomplete");
    }
    closeFile(!failed);
}

void SessionRecorder::closeFile(bool clean) {
    if (!fp_) return;
    if (clean) {   // the end marker is what tells a clean recording from an interrupted one
        uint8_t t[kTrailer]; std::memcpy(t, kEnd, 4); size_t o = 4;
        put<uint32_t>(t, o, written_); put<uint32_t>(t, o, dropped_); put<uint32_t>(t, o, lastT_); put<uint32_t>(t, o, validMask_);
        if (std::fwrite(t, 1, kTrailer, fp_) != kTrailer) { std::lock_guard l(mu_); error_ = "could not finish the recording"; }
    }
    std::fclose(fp_); fp_ = nullptr;
}

} // namespace vs
