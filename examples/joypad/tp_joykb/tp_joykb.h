#pragma once
#include "pch.h"

struct Tp_joykb {
	// ../tp_joykb/pics/keyboard1.png
	static constexpr xx::FrameData _data_pics_keyboard1{ xx::UVRect{2703, 0, 457, 424}, xx::UVRect{}, xx::XY{0.50547, 0.599057}, 0, 0 };
	// ../tp_joykb/pics/keyboard2.png
	static constexpr xx::FrameData _data_pics_keyboard2{ xx::UVRect{1805, 1408, 804, 430}, xx::UVRect{}, xx::XY{0.503731, 0.569767}, 0, 0 };
	// ../tp_joykb/pics/mouse0.png
	static constexpr xx::FrameData _data_pics_mouse0{ xx::UVRect{0, 1408, 360, 573}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/mouse1.png
	static constexpr xx::FrameData _data_pics_mouse1{ xx::UVRect{722, 1408, 360, 572}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/mouse2.png
	static constexpr xx::FrameData _data_pics_mouse2{ xx::UVRect{1083, 1408, 360, 572}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/mouse3.png
	static constexpr xx::FrameData _data_pics_mouse3{ xx::UVRect{1444, 1408, 360, 572}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/mouse4a.png
	static constexpr xx::FrameData _data_pics_mouse4a{ xx::UVRect{361, 1408, 360, 573}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/mouse4b.png
	static constexpr xx::FrameData _data_pics_mouse4b{ xx::UVRect{2610, 0, 50, 116}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox.png
	static constexpr xx::FrameData _data_pics_xbox{ xx::UVRect{0, 0, 2249, 1407}, xx::UVRect{}, xx::XY{0.502446, 0.491827}, 0, 0 };
	// ../tp_joykb/pics/xbox_a.png
	static constexpr xx::FrameData _data_pics_xbox_a{ xx::UVRect{2610, 1328, 182, 161}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_b.png
	static constexpr xx::FrameData _data_pics_xbox_b{ xx::UVRect{2610, 1490, 182, 159}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_dpad.png
	static constexpr xx::FrameData _data_pics_xbox_dpad{ xx::UVRect{2250, 320, 379, 328}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_joy1.png
	static constexpr xx::FrameData _data_pics_xbox_joy1{ xx::UVRect{2250, 0, 336, 319}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_joy1cap.png
	static constexpr xx::FrameData _data_pics_xbox_joy1cap{ xx::UVRect{2587, 649, 292, 255}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_joy2.png
	static constexpr xx::FrameData _data_pics_xbox_joy2{ xx::UVRect{2250, 969, 336, 318}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_joy2cap.png
	static constexpr xx::FrameData _data_pics_xbox_joy2cap{ xx::UVRect{2587, 905, 292, 255}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_joybase.png
	static constexpr xx::FrameData _data_pics_xbox_joybase{ xx::UVRect{2250, 649, 336, 319}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_lb.png
	static constexpr xx::FrameData _data_pics_xbox_lb{ xx::UVRect{2258, 1839, 444, 174}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_lt.png
	static constexpr xx::FrameData _data_pics_xbox_lt{ xx::UVRect{2814, 425, 187, 222}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_map.png
	static constexpr xx::FrameData _data_pics_xbox_map{ xx::UVRect{2390, 1288, 142, 89}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_menu.png
	static constexpr xx::FrameData _data_pics_xbox_menu{ xx::UVRect{2250, 1288, 139, 90}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_rb.png
	static constexpr xx::FrameData _data_pics_xbox_rb{ xx::UVRect{1805, 1839, 452, 174}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_rt.png
	static constexpr xx::FrameData _data_pics_xbox_rt{ xx::UVRect{2630, 425, 183, 223}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_x.png
	static constexpr xx::FrameData _data_pics_xbox_x{ xx::UVRect{2771, 1161, 178, 160}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	// ../tp_joykb/pics/xbox_y.png
	static constexpr xx::FrameData _data_pics_xbox_y{ xx::UVRect{2587, 1161, 183, 166}, xx::UVRect{}, xx::XY{0.5}, 0, 0 };
	xx::Frame pics_keyboard1;
	xx::Frame pics_keyboard2;
	xx::Frame pics_mouse0;
	xx::Frame pics_mouse1;
	xx::Frame pics_mouse2;
	xx::Frame pics_mouse3;
	xx::Frame pics_mouse4a;
	xx::Frame pics_mouse4b;
	xx::Frame pics_xbox;
	xx::Frame pics_xbox_a;
	xx::Frame pics_xbox_b;
	xx::Frame pics_xbox_dpad;
	xx::Frame pics_xbox_joy1;
	xx::Frame pics_xbox_joy1cap;
	xx::Frame pics_xbox_joy2;
	xx::Frame pics_xbox_joy2cap;
	xx::Frame pics_xbox_joybase;
	xx::Frame pics_xbox_lb;
	xx::Frame pics_xbox_lt;
	xx::Frame pics_xbox_map;
	xx::Frame pics_xbox_menu;
	xx::Frame pics_xbox_rb;
	xx::Frame pics_xbox_rt;
	xx::Frame pics_xbox_x;
	xx::Frame pics_xbox_y;

	xx::Shared<xx::GLTexture> Load(std::filesystem::path const& rootPath_, bool generateMipmap_ = true, bool pngAutoPremultiplyAlpla_ = true);
};
