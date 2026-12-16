#pragma once
// Screenshot of the primary monitor, requested from the phone. Saved as JPEG in Pictures\Virtual Steering and
// returned as bytes so it can be streamed to the phone.
#include <cstdint>
#include <string>
#include <vector>

namespace vs {

// Captures, saves and encodes. Returns false on failure. maxWidth limits the size sent to the phone.
bool captureScreenshot(std::vector<uint8_t>& jpeg, std::string& fileName, std::wstring& savedPath, int maxWidth = 1920);

} // namespace vs
