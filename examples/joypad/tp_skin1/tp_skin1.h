#pragma once
#include "pch.h"

struct Tp_skin1 {
	// ../tp_skin1/pics/common_bg_border.png
	static constexpr xx::FrameData _data_pics_common_bg_border{ xx::UVRect{1, 1, 84, 84}, xx::UVRect{}, xx::XY{0.5}, 1, 0 };
	static constexpr xx::UVRect _scale9_pics_common_bg_border{ 41, 41, 2, 2 };
	// ../tp_skin1/pics/s9.png
	static constexpr xx::FrameData _data_pics_s9{ xx::UVRect{88, 71, 20, 20}, xx::UVRect{}, xx::XY{0.5}, 1, 0 };
	static constexpr xx::UVRect _scale9_pics_s9{ 9, 9, 2, 2 };
	// ../tp_skin1/pics/s9w.png
	static constexpr xx::FrameData _data_pics_s9w{ xx::UVRect{88, 1, 32, 32}, xx::UVRect{}, xx::XY{0.5}, 1, 0 };
	static constexpr xx::UVRect _scale9_pics_s9w{ 15, 15, 2, 2 };
	// ../tp_skin1/pics/s9wb.png
	static constexpr xx::FrameData _data_pics_s9wb{ xx::UVRect{1, 175, 40, 40}, xx::UVRect{}, xx::XY{0.5}, 1, 0 };
	static constexpr xx::UVRect _scale9_pics_s9wb{ 19, 19, 2, 2 };
	// ../tp_skin1/pics/tab_bg.png
	static constexpr xx::FrameData _data_pics_tab_bg{ xx::UVRect{88, 36, 32, 32}, xx::UVRect{}, xx::XY{0.5}, 1, 0 };
	static constexpr xx::UVRect _scale9_pics_tab_bg{ 15, 15, 2, 2 };
	// ../tp_skin1/pics/tab_bg_border.png
	static constexpr xx::FrameData _data_pics_tab_bg_border{ xx::UVRect{1, 88, 84, 84}, xx::UVRect{}, xx::XY{0.5}, 1, 0 };
	static constexpr xx::UVRect _scale9_pics_tab_bg_border{ 41, 41, 2, 2 };
	xx::Frame pics_common_bg_border;
	xx::Frame pics_s9;
	xx::Frame pics_s9w;
	xx::Frame pics_s9wb;
	xx::Frame pics_tab_bg;
	xx::Frame pics_tab_bg_border;

	xx::Shared<xx::GLTexture> Load(std::filesystem::path const& rootPath_, bool generateMipmap_ = true, bool pngAutoPremultiplyAlpla_ = true);
};
