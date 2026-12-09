#include "pch.h"
#include "tp_joykb.h"

xx::Shared<xx::GLTexture> Tp_joykb::Load(std::filesystem::path const& rootPath_, bool generateMipmap_, bool pngAutoPremultiplyAlpla_) {
	auto t = xx::GameBase::instance->LoadTexture(xx::U8AsString((rootPath_ / "tp_joykb.png").u8string()), pngAutoPremultiplyAlpla_);
	if (generateMipmap_) t->TryGenerateMipmap();

	this->pics_keyboard1.Fill(t, _data_pics_keyboard1);
	this->pics_keyboard2.Fill(t, _data_pics_keyboard2);
	this->pics_mouse0.Fill(t, _data_pics_mouse0);
	this->pics_mouse1.Fill(t, _data_pics_mouse1);
	this->pics_mouse2.Fill(t, _data_pics_mouse2);
	this->pics_mouse3.Fill(t, _data_pics_mouse3);
	this->pics_mouse4a.Fill(t, _data_pics_mouse4a);
	this->pics_mouse4b.Fill(t, _data_pics_mouse4b);
	this->pics_xbox.Fill(t, _data_pics_xbox);
	this->pics_xbox_a.Fill(t, _data_pics_xbox_a);
	this->pics_xbox_b.Fill(t, _data_pics_xbox_b);
	this->pics_xbox_dpad.Fill(t, _data_pics_xbox_dpad);
	this->pics_xbox_joy1.Fill(t, _data_pics_xbox_joy1);
	this->pics_xbox_joy1cap.Fill(t, _data_pics_xbox_joy1cap);
	this->pics_xbox_joy2.Fill(t, _data_pics_xbox_joy2);
	this->pics_xbox_joy2cap.Fill(t, _data_pics_xbox_joy2cap);
	this->pics_xbox_joybase.Fill(t, _data_pics_xbox_joybase);
	this->pics_xbox_lb.Fill(t, _data_pics_xbox_lb);
	this->pics_xbox_lt.Fill(t, _data_pics_xbox_lt);
	this->pics_xbox_map.Fill(t, _data_pics_xbox_map);
	this->pics_xbox_menu.Fill(t, _data_pics_xbox_menu);
	this->pics_xbox_rb.Fill(t, _data_pics_xbox_rb);
	this->pics_xbox_rt.Fill(t, _data_pics_xbox_rt);
	this->pics_xbox_x.Fill(t, _data_pics_xbox_x);
	this->pics_xbox_y.Fill(t, _data_pics_xbox_y);
	return t;
};
