// Tests for telemetry recording and the session library. Exits non-zero on the first failure.
#include "telemetry/Recorder.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;
using namespace vs;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

static fs::path tempDir(const char* name) {
    fs::path d = fs::temp_directory_path() / (std::string("vs_rec_") + name);
    std::error_code ec; fs::remove_all(d, ec); fs::create_directories(d, ec); return d;
}
static TelemetryFrame frame(float speed, uint32_t valid = TvSpeed | TvRpm | TvGear | TvInputs | TvLap | TvLapTime, uint8_t state = SsDriving) {
    TelemetryFrame f; f.valid = valid; f.sessionState = state; f.gameId = 3; f.speedMps = speed; f.rpm = 1000 + speed * 10; f.gear = 3;
    f.throttle = 0.5f; f.brake = 0.f; f.steer = -0.25f; f.lap = 2; f.lapMs = 61234; return f;
}
static void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static std::vector<fs::path> files(const fs::path& d) { std::vector<fs::path> v; for (auto& e : fs::directory_iterator(d)) if (e.path().extension() == ".vsr") v.push_back(e.path()); return v; }
static int lines(const std::string& s) { int n = 0; for (char c : s) n += c == '\n'; return n; }
static int commas(const std::string& s) { int n = 0; for (char c : s) n += c == ','; return n; }

// Writes a recording file by hand (header + n records + optional end marker), independent of SessionRecorder.
static fs::path writeRaw(const fs::path& dir, const char* name, int n, bool trailer, int extraBytes = 0) {
    fs::path f = dir / name;
    std::ofstream o(f, std::ios::binary);
    std::string meta = "{\"app\":\"t\",\"game\":\"Test game\",\"gameId\":7,\"start\":\"2026-01-02 03:04:05\",\"startUnixMs\":1767323045000}";
    uint8_t h[12]; std::memcpy(h, "VSTR", 4); uint16_t ver = 1, rs = sessions::kRecordSize; uint32_t ml = uint32_t(meta.size());
    std::memcpy(h + 4, &ver, 2); std::memcpy(h + 6, &rs, 2); std::memcpy(h + 8, &ml, 4);
    o.write(reinterpret_cast<char*>(h), 12); o.write(meta.data(), std::streamsize(meta.size()));
    uint8_t rec[sessions::kRecordSize]; uint32_t last = 0;
    for (int i = 0; i < n; ++i) { Sample s; s.tMs = uint32_t(i * 33); s.f = frame(float(i % 80)); sessions::encode(s, rec); o.write(reinterpret_cast<char*>(rec), sessions::kRecordSize); last = s.tMs; }
    if (extraBytes) { char junk[512] = {1}; o.write(junk, extraBytes); }
    if (trailer) { uint8_t t[20]; std::memcpy(t, "VEND", 4); uint32_t a = uint32_t(n), b = 0, m = TvSpeed | TvRpm | TvGear | TvInputs | TvLap | TvLapTime; std::memcpy(t + 4, &a, 4); std::memcpy(t + 8, &b, 4); std::memcpy(t + 12, &last, 4); std::memcpy(t + 16, &m, 4); o.write(reinterpret_cast<char*>(t), 20); }
    return f;
}

int main() {
    // ---- one record round trip, every field ----
    {
        Sample a; a.tMs = 123456; a.f.valid = 0x3FFFF; a.f.sessionState = SsDriving; a.f.gear = -1; a.f.flags = TfAbs | TfPitLimiter; a.f.position = 7;
        a.f.speedMps = 55.5f; a.f.rpm = 7123.f; a.f.maxRpm = 8000.f; a.f.fuelL = 31.5f; a.f.fuelCapL = 60.f; a.f.engineTempC = 92.f; a.f.oilTempC = 101.f;
        a.f.tyreTempC[0] = 70; a.f.tyreTempC[1] = 71; a.f.tyreTempC[2] = 72; a.f.tyreTempC[3] = 73; a.f.lap = 12; a.f.lapMs = 83000; a.f.lastLapMs = 84000; a.f.bestLapMs = 82000;
        a.f.throttle = .9f; a.f.brake = .1f; a.f.steer = -.3f; a.f.slip = 1.2f; a.f.surfaceRumble = .4f; a.f.impactG = 2.5f;
        uint8_t b[sessions::kRecordSize]; sessions::encode(a, b); Sample c; sessions::decode(b, c);
        CHECK(c.tMs == a.tMs && c.f.valid == a.f.valid && c.f.gear == -1 && c.f.flags == a.f.flags && c.f.position == 7 && c.f.speedMps == 55.5f && c.f.maxRpm == 8000.f);
        CHECK(c.f.fuelL == 31.5f && c.f.tyreTempC[3] == 73 && c.f.lap == 12 && c.f.lastLapMs == 84000 && c.f.bestLapMs == 82000 && c.f.steer == -.3f && c.f.slip == 1.2f && c.f.impactG == 2.5f);
    }

    // ---- record, stop, read back: order, timestamps, validity, completeness ----
    fs::path dir = tempDir("a");
    {
        SessionRecorder rec; rec.setFolder(dir);
        std::string err; CHECK(rec.start("Test Game", 3, err) && err.empty() && rec.active());
        for (int i = 0; i < 150; ++i) {
            TelemetryFrame f = frame(float(i));
            if (i == 10) { f.valid = TvSpeed; f.rpm = 99999.f; f.gear = 6; }   // only speed is valid: the garbage in rpm and gear must never surface
            rec.feed(f, "Test Game"); sleepMs(2);
        }
        rec.feed(frame(1.f, TvSpeed, SsPaused), "Test Game");    // paused: not recorded
        rec.feed(frame(1.f, TvSpeed, SsMenu), "Test Game");      // menu: not recorded
        rec.stop();
        CHECK(!rec.active());
        auto fl = files(dir); CHECK(fl.size() == 1);
        SessionInfo info; std::vector<Sample> v; CHECK(sessions::load(fl[0], info, v));
        CHECK(info.complete && info.error.empty() && info.samples == 150 && info.dropped == 0 && v.size() == 150);
        CHECK(info.game == "Test Game" && info.gameId == 3 && !info.startIso.empty() && info.startUnixMs > 1700000000000ull);
        bool ordered = true; for (size_t i = 1; i < v.size(); ++i) if (v[i].tMs < v[i - 1].tMs) ordered = false;
        CHECK(ordered && v.front().tMs <= 5 && v.back().tMs >= 250 && info.durationMs == v.back().tMs);   // real timestamps, ~2 ms apart
        CHECK(v[10].f.valid == TvSpeed);                                                              // the validity mask survives
        CHECK((info.validMask & TvSpeed) && (info.validMask & TvLap) && !(info.validMask & TvFuel));
        CHECK(v[149].f.speedMps == 149.f && v[149].f.sessionState == SsDriving);
        // CSV: valid cells only, one row per sample, every row has the same number of columns
        fs::path csv = dir / "out.csv"; std::string cerr;
        CHECK(sessions::exportCsv(fl[0], csv, cerr));
        std::ifstream cf(csv); std::stringstream ss; ss << cf.rdbuf(); std::string text = ss.str();
        CHECK(lines(text) == 150 + 2);
        std::istringstream is(text); std::string line, header; std::getline(is, line); std::getline(is, header);
        CHECK(line[0] == '#' && header.rfind("time_s,", 0) == 0);
        int cols = commas(header), badRows = 0, row = 0; bool row10Ok = false;
        while (std::getline(is, line)) { if (commas(line) != cols) ++badRows; if (row == 10) row10Ok = line.find("99999") == std::string::npos && line.find(",10,") != std::string::npos; ++row; }
        CHECK(badRows == 0 && row10Ok);   // the invalid rpm (99999) is an empty cell, not a number
    }

    // ---- automatic recording starts by itself (and only when enabled) ----
    {
        fs::path d = tempDir("auto"); SessionRecorder rec; rec.setFolder(d);
        rec.feed(frame(10.f), "AutoGame"); CHECK(!rec.active());                 // auto is off by default
        rec.setAuto(true); CHECK(rec.autoEnabled());
        rec.feed(frame(10.f, TvSpeed, SsMenu), "AutoGame"); CHECK(!rec.active()); // not driving yet
        rec.feed(frame(10.f), "AutoGame"); CHECK(rec.active() && rec.status().autoStarted);
        for (int i = 0; i < 20; ++i) { rec.feed(frame(float(i)), "AutoGame"); sleepMs(1); }
        rec.stop();
        { SessionInfo ai; std::vector<Sample> av; CHECK(sessions::load(files(d)[0], ai, av) && ai.complete && ai.error.empty() && av.size() >= 20 && av.front().tMs < 50);   // the first timestamp is near zero, never a huge wrapped value
          bool ord = true; for (size_t k = 1; k < av.size(); ++k) if (av[k].tMs < av[k - 1].tMs) ord = false; CHECK(ord); }
        SessionRecorder rec2; rec2.setFolder(d); CHECK(rec2.autoEnabled());       // the setting is remembered
        CHECK(files(d).size() == 1 && sessions::inspect(files(d)[0]).game == "AutoGame");
    }

    // ---- an automatic recording ends by itself when the game goes quiet (tick() runs even without frames) ----
    {
        fs::path d = tempDir("quiet"); SessionRecorder rec; rec.setFolder(d); rec.setAuto(true); rec.setAutoStopForTest(std::chrono::milliseconds(120));
        rec.feed(frame(5.f), "QuietGame"); CHECK(rec.active());
        sleepMs(60); rec.tick(); CHECK(rec.active());      // still within the grace period
        sleepMs(150); rec.tick(); CHECK(!rec.active());    // no frames for a while: finished by itself
        SessionInfo ai = sessions::inspect(files(d)[0]); CHECK(ai.complete && ai.samples == 1);
        // a manual recording is never ended by silence
        SessionRecorder m; m.setFolder(d); m.setAutoStopForTest(std::chrono::milliseconds(50)); std::string e; CHECK(m.start("Manual", 1, e)); sleepMs(120); m.tick(); CHECK(m.active()); m.stop();
    }

    // ---- interrupted recordings are readable and flagged ----
    {
        fs::path d = tempDir("cut");
        fs::path whole = writeRaw(d, "whole.vsr", 100, true);
        SessionInfo i1; std::vector<Sample> v1; CHECK(sessions::load(whole, i1, v1) && i1.complete && i1.samples == 100 && i1.game == "Test game" && i1.gameId == 7);
        fs::path noEnd = writeRaw(d, "noend.vsr", 100, false);
        SessionInfo i2; std::vector<Sample> v2; CHECK(sessions::load(noEnd, i2, v2) && !i2.complete && i2.samples == 100);   // crash: all complete records survive
        fs::path half = writeRaw(d, "half.vsr", 100, false, 40);                                                            // died mid-record
        SessionInfo i3; std::vector<Sample> v3; CHECK(sessions::load(half, i3, v3) && !i3.complete && i3.samples == 100 && v3.back().tMs == 99 * 33);
        fs::path bad = d / "bad.vsr"; { std::ofstream o(bad, std::ios::binary); o << "this is not a recording at all"; }
        SessionInfo i4; std::vector<Sample> v4; CHECK(!sessions::load(bad, i4, v4) && !i4.error.empty() && v4.empty());
        fs::path shortHdr = d / "short.vsr"; { std::ofstream o(shortHdr, std::ios::binary); o << "VSTR"; }
        SessionInfo i5; std::vector<Sample> v5; CHECK(!sessions::load(shortHdr, i5, v5) && !i5.error.empty());
        fs::path newer = writeRaw(d, "newer.vsr", 3, true); { std::fstream f(newer, std::ios::in | std::ios::out | std::ios::binary); f.seekp(4); uint16_t v = 9; f.write(reinterpret_cast<char*>(&v), 2); }
        SessionInfo i6; std::vector<Sample> v6; CHECK(!sessions::load(newer, i6, v6) && i6.error.find("newer") != std::string::npos);
        fs::path wrongCount = writeRaw(d, "count.vsr", 10, true); { std::fstream f(wrongCount, std::ios::in | std::ios::out | std::ios::binary); f.seekp(-16, std::ios::end); uint32_t n = 99; f.write(reinterpret_cast<char*>(&n), 4); }
        SessionInfo i7; std::vector<Sample> v7; sessions::load(wrongCount, i7, v7); CHECK(!i7.complete && !i7.error.empty());   // a count that does not match is damage, not success
        // list(): newest first, every file inspected, one bad file does not hide the others
        auto lst = sessions::list(d); CHECK(lst.size() == 7);
        // quickInfo agrees with a full read for clean files, and falls back to reading for interrupted ones
        SessionInfo q1 = sessions::quickInfo(whole); CHECK(q1.complete && q1.samples == 100 && q1.durationMs == i1.durationMs && q1.validMask == i1.validMask && q1.game == "Test game");
        SessionInfo q2 = sessions::quickInfo(half); CHECK(!q2.complete && q2.samples == 100);
        SessionInfo q3 = sessions::quickInfo(wrongCount); CHECK(!q3.complete);
    }

    // ---- the queue is bounded; dropped samples are counted and saved ----
    {
        fs::path d = tempDir("full"); SessionRecorder rec; rec.setFolder(d);
        std::string err; CHECK(rec.start("Slow disk", 1, err));
        rec.pauseWriterForTest(true);
        const int total = int(SessionRecorder::kQueueCap) + 700;
        for (int i = 0; i < total; ++i) rec.feed(frame(float(i % 100)), "Slow disk");
        CHECK(rec.status().dropped >= 700);
        rec.stop();
        SessionInfo info; std::vector<Sample> v; CHECK(sessions::load(files(d)[0], info, v));
        CHECK(info.complete && info.dropped >= 700 && info.samples == SessionRecorder::kQueueCap && info.samples + info.dropped == uint32_t(total));
    }

    // ---- a folder that cannot be written is an error message, not a crash ----
    {
        fs::path d = tempDir("deny"); fs::path blocker = d / "afile"; { std::ofstream o(blocker); o << "x"; }
        SessionRecorder rec; rec.setFolder(blocker / "sub");        // a path below a file: cannot exist
        std::string err; CHECK(!rec.start("G", 1, err) && !err.empty() && !rec.active());
        CHECK(!rec.status().error.empty());
        rec.feed(frame(1.f), "G"); rec.stop();                      // feeding and stopping a recorder that never started is harmless
    }

    // ---- start twice, stop twice, stop without start ----
    {
        fs::path d = tempDir("twice"); SessionRecorder rec; rec.setFolder(d); std::string err;
        rec.stop(); CHECK(rec.start("G", 1, err) && rec.start("G", 1, err)); rec.stop(); rec.stop();
        CHECK(files(d).size() == 1);
    }

    // ---- library: rename, list order, delete ----
    {
        fs::path d = tempDir("lib");
        fs::path a = writeRaw(d, "a.vsr", 10, true), b = writeRaw(d, "b.vsr", 20, true);
        CHECK(sessions::rename(a, "Monza quali\nrun"));
        SessionInfo ia = sessions::inspect(a); CHECK(ia.name == "Monza quali run");
        SessionInfo ib = sessions::inspect(b); CHECK(ib.name.rfind("Test game ", 0) == 0);
        CHECK(sessions::remove(a) && !fs::exists(a) && !fs::exists(fs::path(a.string() + ".name")) && sessions::list(d).size() == 1);
        CHECK(!sessions::remove(d / "missing.vsr"));
    }

    // ---- a large recording opens quickly ----
    {
        fs::path d = tempDir("big"); fs::path f = writeRaw(d, "big.vsr", 300000, true);   // about 29 MB
        auto t0 = std::chrono::steady_clock::now();
        SessionInfo info; std::vector<Sample> v; CHECK(sessions::load(f, info, v) && info.complete && v.size() == 300000);
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        CHECK(ms < 5000);
        std::printf("large recording: %zu samples (%.0f MB) loaded in %.0f ms\n", v.size(), double(info.bytes) / 1048576.0, ms);
        std::string e; CHECK(sessions::exportCsv(f, d / "big.csv", e));
    }

    // ---- flight data: stored in the optional record tail, shown in CSV only when present; old files are unaffected ----
    {
        TelemetryFrame ff; ff.valid = TvFlightMask | TvRpm; ff.sessionState = SsDriving; ff.rpm = 2300.f;
        ff.airspeedMps = 61.5f; ff.altitudeM = 1524.f; ff.vsiMps = -2.5f; ff.headingDeg = 271.f; ff.pitchDeg = 4.5f; ff.bankDeg = -12.f;
        ff.gForce = 1.25f; ff.flaps = .5f; ff.gearDown = 1;
        Sample a; a.tMs = 77; a.f = ff;
        uint8_t full[sessions::kRecordSizeWrite]; sessions::encodeFull(a, full);
        Sample c; sessions::decodeFull(full, sessions::kRecordSizeWrite, c);
        CHECK(c.f.valid == ff.valid && c.f.airspeedMps == 61.5f && c.f.altitudeM == 1524.f && c.f.vsiMps == -2.5f && c.f.headingDeg == 271.f);
        CHECK(c.f.pitchDeg == 4.5f && c.f.bankDeg == -12.f && c.f.gForce == 1.25f && c.f.flaps == .5f && c.f.gearDown == 1 && c.f.rpm == 2300.f);
        // a record from an older file (no tail) must not claim flight values it does not have
        Sample d; sessions::decodeFull(full, sessions::kRecordSize, d);
        CHECK(!(d.f.valid & TvFlightMask) && (d.f.valid & TvRpm) && d.f.airspeedMps == 0.f);

        fs::path d2 = tempDir("flight"); SessionRecorder rec; rec.setFolder(d2);
        std::string err; CHECK(rec.start("Flight Test", 6, err));
        for (int i = 0; i < 40; ++i) { TelemetryFrame g = ff; g.altitudeM = 1000.f + float(i); rec.feed(g, "Flight Test"); sleepMs(1); }
        rec.stop();
        auto fl = files(d2); CHECK(fl.size() == 1);
        SessionInfo info; std::vector<Sample> v; CHECK(sessions::load(fl[0], info, v));
        CHECK(info.complete && v.size() == 40 && v[39].f.altitudeM == 1039.f && v[0].f.gearDown == 1 && (info.validMask & TvAirspeed));
        fs::path csv = d2 / "f.csv"; std::string cerr; CHECK(sessions::exportCsv(fl[0], csv, cerr));
        std::ifstream cf(csv); std::stringstream ss; ss << cf.rdbuf(); std::string text = ss.str();
        std::istringstream is(text); std::string line, header; std::getline(is, line); std::getline(is, header);
        CHECK(header.find(",airspeed_mps,altitude_m,") != std::string::npos && header.rfind("gear_down") == header.size() - 9);
        int cols = commas(header), bad = 0, rows = 0; while (std::getline(is, line)) { if (commas(line) != cols) ++bad; ++rows; }
        CHECK(bad == 0 && rows == 40);
        // a driving recording keeps exactly its old columns
        fs::path d3 = tempDir("carcsv"); SessionRecorder r2; r2.setFolder(d3); CHECK(r2.start("Car", 1, err));
        for (int i = 0; i < 5; ++i) { r2.feed(frame(float(i)), "Car"); sleepMs(1); }
        r2.stop(); auto f3 = files(d3); fs::path csv3 = d3 / "c.csv"; CHECK(f3.size() == 1 && sessions::exportCsv(f3[0], csv3, cerr));
        std::ifstream cf3(csv3); std::stringstream s3; s3 << cf3.rdbuf(); CHECK(s3.str().find("airspeed_mps") == std::string::npos);
    }

    std::printf(g_fail ? "%d FAILED\n" : "ALL PASSED\n", g_fail);
    return g_fail ? 1 : 0;
}
