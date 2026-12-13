#include "pch.h"
#include "tp_skin1.h"

xx::Shared<xx::GLTexture> Tp_skin1::Load(std::filesystem::path const& rootPath_, bool generateMipmap_, bool pngAutoPremultiplyAlpla_) {
	auto t = xx::GameBase::instance->LoadTexture(xx::U8AsString((rootPath_ / "tp_skin1.png").u8string()), pngAutoPremultiplyAlpla_);
	if (generateMipmap_) t->TryGenerateMipmap();

	this->pics_common_bg_border.Fill(t, _data_pics_common_bg_border);
	this->pics_s9.Fill(t, _data_pics_s9);
	this->pics_s9w.Fill(t, _data_pics_s9w);
	this->pics_s9wb.Fill(t, _data_pics_s9wb);
	this->pics_settings_arrow_left.Fill(t, _data_pics_settings_arrow_left);
	this->pics_settings_arrow_right.Fill(t, _data_pics_settings_arrow_right);
	this->pics_settings_button.Fill(t, _data_pics_settings_button);
	this->pics_settings_button_back.Fill(t, _data_pics_settings_button_back);
	this->pics_settings_button_clear.Fill(t, _data_pics_settings_button_clear);
	this->pics_settings_checkbox_off.Fill(t, _data_pics_settings_checkbox_off);
	this->pics_settings_checkbox_on.Fill(t, _data_pics_settings_checkbox_on);
	this->pics_settings_group.Fill(t, _data_pics_settings_group);
	this->pics_settings_panel.Fill(t, _data_pics_settings_panel);
	this->pics_settings_slider_fill.Fill(t, _data_pics_settings_slider_fill);
	this->pics_settings_slider_thumb.Fill(t, _data_pics_settings_slider_thumb);
	this->pics_settings_slider_track.Fill(t, _data_pics_settings_slider_track);
	this->pics_settings_speaker_off.Fill(t, _data_pics_settings_speaker_off);
	this->pics_settings_speaker_on.Fill(t, _data_pics_settings_speaker_on);
	this->pics_tab_bg.Fill(t, _data_pics_tab_bg);
	this->pics_tab_bg_border.Fill(t, _data_pics_tab_bg_border);
	return t;
};
