// Linux: SHOT button. Uses whichever screenshot tool the desktop has (Wayland and X11), saves a JPEG in
// ~/Pictures/Virtual Steering and returns the bytes for the phone.
#include "Screenshot.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace vs {

namespace fs = std::filesystem;

namespace {
bool have(const char* tool) { return std::system((std::string("command -v ") + tool + " >/dev/null 2>&1").c_str()) == 0; }
std::string quote(const std::string& s) { return "'" + s + "'"; }   // our own paths only: no quotes inside
}

bool captureScreenshot(std::vector<uint8_t>& jpeg, std::string& fileName, std::wstring& savedPath, int /*maxWidth*/) {
    const char* home = std::getenv("HOME");
    fs::path dir = fs::path(home ? home : "/tmp") / "Pictures" / "Virtual Steering";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::time_t t = std::time(nullptr);
    char name[64];
    std::strftime(name, sizeof name, "Screenshot %Y-%m-%d %H%M%S.jpg", std::localtime(&t));
    fs::path out = dir / name;
    const std::string o = quote(out.string());

    // JPEG-capable tools first; the PNG-only ones are converted with ImageMagick if it is there.
    std::string cmd;
    if (std::getenv("WAYLAND_DISPLAY") && have("grim")) cmd = "grim -t jpeg -q 85 " + o;
    else if (have("spectacle")) cmd = "spectacle -b -n -f -o " + o;
    else if (std::getenv("DISPLAY") && have("scrot")) cmd = "scrot -o -q 85 " + o;
    else if (std::getenv("DISPLAY") && have("import")) cmd = "import -window root -quality 85 " + o;
    else if (std::getenv("DISPLAY") && have("xfce4-screenshooter")) cmd = "xfce4-screenshooter -f -s " + o;
    else if (have("gnome-screenshot") && have("convert")) {
        fs::path png = dir / ".vs-shot.png";
        cmd = "gnome-screenshot -f " + quote(png.string()) + " && convert " + quote(png.string()) + " -quality 85 " + o +
              " && rm -f " + quote(png.string());
    }
    if (cmd.empty() || std::system((cmd + " >/dev/null 2>&1").c_str()) != 0 || !fs::exists(out)) return false;

    std::ifstream f(out, std::ios::binary);
    jpeg.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (jpeg.empty()) return false;
    fileName = name;
    std::string p = out.string();
    savedPath.assign(p.begin(), p.end());
    return true;
}

} // namespace vs
