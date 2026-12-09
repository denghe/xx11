#pragma once

#include <filesystem>

namespace xx { struct GameBase; }

// Runs deterministic GPU readback checks in a hidden window; writes PPM images.
int RunMeshingSmoke(xx::GameBase& game, std::filesystem::path const& outputDir);

// Measures a full 4096 x 512 x 4096 load without Present or a frame-rate cap.
int RunMeshingLoadBenchmark(xx::GameBase& game, std::filesystem::path const& outputDir);
