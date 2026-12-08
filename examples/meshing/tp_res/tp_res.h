#pragma once
#include "pch.h"

struct Tp_res {
	// ../tp_res/pics/damage_numbers.png
	static constexpr xx::FrameData _data_pics_damage_numbers{ xx::UVRect{0, 0, 120, 13}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_res/pics/heart.png
	static constexpr xx::FrameData _data_pics_heart{ xx::UVRect{0, 14, 29, 24}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	xx::Frame pics_damage_numbers;
	xx::Frame pics_heart;

	xx::Shared<xx::GLTexture> Load(std::filesystem::path const& rootPath_, bool generateMipmap_ = true, bool pngAutoPremultiplyAlpla_ = true);
};
