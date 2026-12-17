#pragma once
#include <cstdint>
#include <vector>

namespace snake::soundtrack {
inline constexpr unsigned sampleRate = 48000, channels = 2, bars = 16, trackCount = 24;
unsigned barFrames(unsigned track);
std::vector<std::int16_t> render(unsigned track);
}
