// Command-line access to recordings: list, show details, export CSV. Useful for scripts and for checking a recording without Studio.
//   session_tool list <folder>      session_tool info <file.vsr>      session_tool csv <file.vsr> <out.csv>
#include "telemetry/Recorder.h"

#include <cstdio>
#include <cstring>

using namespace vs;

static void show(const SessionInfo& s) {
    std::printf("%s | %s | game=%s | start=%s | %u samples | %.1f s | %u dropped | fields=0x%X | %s%s%s\n", s.path.filename().string().c_str(), s.name.c_str(),
                s.game.c_str(), s.startIso.c_str(), s.samples, s.durationMs / 1000.0, s.dropped, s.validMask, s.complete ? "complete" : "INCOMPLETE",
                s.error.empty() ? "" : " | error: ", s.error.c_str());
}

int main(int argc, char** argv) {
    if (argc >= 3 && !std::strcmp(argv[1], "list")) { for (auto& s : sessions::list(argv[2])) show(s); return 0; }
    if (argc >= 3 && !std::strcmp(argv[1], "info")) { SessionInfo s = sessions::inspect(argv[2]); show(s); return s.error.empty() ? 0 : 1; }
    if (argc >= 4 && !std::strcmp(argv[1], "csv")) { std::string err; if (!sessions::exportCsv(argv[2], argv[3], err)) { std::printf("export failed: %s\n", err.c_str()); return 1; } std::printf("exported to %s\n", argv[3]); return 0; }
    std::printf("usage: session_tool list <folder> | info <file> | csv <file> <out.csv>\n");
    return 2;
}
