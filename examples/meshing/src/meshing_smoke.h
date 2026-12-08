#pragma once

#include <filesystem>

namespace xx { struct GameBase; }

// Runs deterministic GPU readback checks in a hidden window; writes PPM images.
int RunMeshingSmoke(xx::GameBase& game, std::filesystem::path const& outputDir);
