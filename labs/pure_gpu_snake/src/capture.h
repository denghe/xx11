#pragma once

#include <windows.h>
#include <filesystem>
#include <vector>

namespace snake {

struct Screenshot {
    std::vector<BYTE> dib;
    std::vector<BYTE> sdrPng;
    std::vector<BYTE> hdrPng;
    std::filesystem::path savedFile;
};

// Capture and save on a worker. Publish clipboard images from the window thread.
Screenshot captureWindow(HWND window, bool hdr);
bool copyScreenshot(HWND window, const Screenshot& shot);

// Input rows contain scRGB RGBA16F (HDR) or BGRA8 (SDR).
Screenshot encodeScreenshot(const void* pixels, UINT width, UINT height, UINT pitch, bool hdr, bool saveFile);

} // namespace snake
