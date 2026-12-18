// Command-line access to recordings: list, show details, export CSV. Useful for scripts and for checking a recording without Studio.
//   session_tool list <folder>      session_tool info <file.vsr>      session_tool csv <file.vsr> <out.csv>
//   session_tool synth <out.vsr>    writes a made-up 5.5-lap session (for trying the Analyzer without a game)
#include "telemetry/Recorder.h"

#include <cstdio>
#include <cmath>
#include <cstring>
#include <fstream>

using namespace vs;

static void show(const SessionInfo& s) {
    std::printf("%s | %s | game=%s | start=%s | %u samples | %.1f s | %u dropped | fields=0x%X | %s%s%s\n", s.path.filename().string().c_str(), s.name.c_str(),
                s.game.c_str(), s.startIso.c_str(), s.samples, s.durationMs / 1000.0, s.dropped, s.validMask, s.complete ? "complete" : "INCOMPLETE",
                s.error.empty() ? "" : " | error: ", s.error.c_str());
}

// A made-up circuit: speed is a known function of distance, lap 4 is slower through one zone. Marked as such in the metadata.
static bool synth(const char* path) {
    std::ofstream o(path, std::ios::binary);
    if (!o) return false;
    std::string meta = "{\"app\":\"synthetic\",\"game\":\"Synthetic demo circuit\",\"gameId\":0,\"start\":\"2026-01-01 12:00:00\",\"startUnixMs\":1767268800000}";
    uint8_t h[12]; std::memcpy(h, "VSTR", 4); uint16_t ver = sessions::kVersion, rs = sessions::kRecordSize; uint32_t ml = static_cast<uint32_t>(meta.size());
    std::memcpy(h + 4, &ver, 2); std::memcpy(h + 6, &rs, 2); std::memcpy(h + 8, &ml, 4);
    o.write(reinterpret_cast<char*>(h), 12); o.write(meta.data(), static_cast<std::streamsize>(meta.size()));
    const double L = 2000; double d = 0, t = 0, lapT = 0; int lap = 1; uint32_t last = 0, n = 0, mask = TvSpeed | TvRpm | TvGear | TvInputs | TvLap | TvLapTime | TvLastLap | TvEngineTemp | TvMaxRpm, tEnd = 0;
    auto speed = [&](double x, int lp) { double v = 40 + 20 * std::sin(2 * 3.14159265358979 * x / L * 2); if (lp == 4 && x > 500 && x < 700) v *= 0.85; if (lp == 3 && x > 1200 && x < 1300) v *= 0.93; return v; };
    uint8_t rec[sessions::kRecordSize];
    while (lap + d / L < 6.5) {
        double v = speed(d, lap), vn = speed(d + v * 0.033, lap);
        Sample s; s.tMs = static_cast<uint32_t>(t * 1000 + 0.5); TelemetryFrame& f = s.f;
        f.valid = mask; f.sessionState = SsDriving; f.speedMps = static_cast<float>(v); f.rpm = static_cast<float>(v * 110); f.maxRpm = 8000; f.gear = static_cast<int8_t>(std::min(6, std::max(1, int(v / 12))));
        f.engineTempC = static_cast<float>(80 + 0.8 * t / 60.0); f.throttle = vn >= v ? 1.f : 0.f; f.brake = vn - v < -0.25 ? 0.8f : 0.f; f.steer = static_cast<float>(0.4 * std::sin(2 * 3.14159265358979 * d / L * 3));
        f.lap = static_cast<uint16_t>(lap); f.lapMs = static_cast<uint32_t>(lapT * 1000); f.lastLapMs = last;
        sessions::encode(s, rec); o.write(reinterpret_cast<char*>(rec), sizeof rec); ++n; tEnd = s.tMs;
        double step = 0.030 + 0.006 * (n % 2); d += v * step; t += step; lapT += step;
        if (d >= L) { d -= L; last = static_cast<uint32_t>(lapT * 1000 + 0.5); lapT = 0; ++lap; }
    }
    uint8_t tr[20]; std::memcpy(tr, "VEND", 4); uint32_t z = 0; std::memcpy(tr + 4, &n, 4); std::memcpy(tr + 8, &z, 4); std::memcpy(tr + 12, &tEnd, 4); std::memcpy(tr + 16, &mask, 4);
    o.write(reinterpret_cast<char*>(tr), 20);
    return static_cast<bool>(o);
}

int main(int argc, char** argv) {
    if (argc >= 3 && !std::strcmp(argv[1], "synth")) { if (!synth(argv[2])) { std::printf("cannot write %s\n", argv[2]); return 1; } std::printf("wrote %s\n", argv[2]); return 0; }
    if (argc >= 3 && !std::strcmp(argv[1], "list")) { for (auto& s : sessions::list(argv[2])) show(s); return 0; }
    if (argc >= 3 && !std::strcmp(argv[1], "info")) { SessionInfo s = sessions::inspect(argv[2]); show(s); return s.error.empty() ? 0 : 1; }
    if (argc >= 4 && !std::strcmp(argv[1], "csv")) { std::string err; if (!sessions::exportCsv(argv[2], argv[3], err)) { std::printf("export failed: %s\n", err.c_str()); return 1; } std::printf("exported to %s\n", argv[3]); return 0; }
    std::printf("usage: session_tool list <folder> | info <file> | csv <file> <out.csv> | synth <out.vsr>\n");
    return 2;
}
