#pragma once
#include "pch.h"

// Imports one FBX animation and rasterizes it into independent xx::Frame textures.
// Intended for low-poly sprite baking, not real-time 3D rendering.
struct FbxFrameBaker {
	static std::vector<xx::Frame> Bake(
		std::filesystem::path const& fbxPath,
		std::string_view animationName,
		uint32_t framesPerSecond,
		int32_t width = 144,
		int32_t height = 144);
};
