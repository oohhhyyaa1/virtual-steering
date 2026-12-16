#include "Screenshot.h"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace vs {

namespace {
bool jpegClsid(CLSID& out) {
    UINT n = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&n, &size);
    if (!size) return false;
    std::vector<uint8_t> buf(size);
    auto* enc = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    Gdiplus::GetImageEncoders(n, size, enc);
    for (UINT i = 0; i < n; ++i)
        if (wcscmp(enc[i].MimeType, L"image/jpeg") == 0) { out = enc[i].Clsid; return true; }
    return false;
}
} // namespace

bool captureScreenshot(std::vector<uint8_t>& jpeg, std::string& fileName, std::wstring& savedPath, int maxWidth) {
    Gdiplus::GdiplusStartupInput in;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &in, nullptr) != Gdiplus::Ok) return false;
    bool ok = false;
    {
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        int w = sw, h = sh;
        if (w > maxWidth) { h = h * maxWidth / w; w = maxWidth; }
        HDC screen = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(screen);
        HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
        HGDIOBJ old = SelectObject(mem, bmp);
        SetStretchBltMode(mem, HALFTONE);
        StretchBlt(mem, 0, 0, w, h, screen, 0, 0, sw, sh, SRCCOPY | CAPTUREBLT);
        SelectObject(mem, old);

        CLSID clsid;
        IStream* stream = nullptr;
        if (jpegClsid(clsid) && SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &stream))) {
            Gdiplus::Bitmap image(bmp, nullptr);
            Gdiplus::EncoderParameters params{};
            ULONG quality = 85;
            params.Count = 1;
            params.Parameter[0].Guid = Gdiplus::EncoderQuality;
            params.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
            params.Parameter[0].NumberOfValues = 1;
            params.Parameter[0].Value = &quality;
            if (image.Save(stream, &clsid, &params) == Gdiplus::Ok) {
                HGLOBAL hg = nullptr;
                GetHGlobalFromStream(stream, &hg);
                STATSTG st{};
                stream->Stat(&st, STATFLAG_NONAME);
                size_t n = static_cast<size_t>(st.cbSize.QuadPart);
                if (void* p = GlobalLock(hg)) {
                    jpeg.assign(static_cast<uint8_t*>(p), static_cast<uint8_t*>(p) + n);
                    GlobalUnlock(hg);
                    ok = !jpeg.empty();
                }
            }
            stream->Release();
        }
        DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
    }
    Gdiplus::GdiplusShutdown(token);
    if (!ok) return false;

    // Name and save next to the user's pictures.
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    char name[64];
    strftime(name, sizeof name, "Screenshot %Y-%m-%d %H%M%S.jpg", &tm);
    fileName = name;
    PWSTR pics = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pics))) {
        std::filesystem::path dir = std::filesystem::path(pics) / L"Virtual Steering";
        CoTaskMemFree(pics);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::filesystem::path file = dir / std::filesystem::path(name);
        std::ofstream f(file, std::ios::binary);
        if (f.write(reinterpret_cast<const char*>(jpeg.data()), static_cast<std::streamsize>(jpeg.size()))) savedPath = file.wstring();
    }
    return true;
}

} // namespace vs
