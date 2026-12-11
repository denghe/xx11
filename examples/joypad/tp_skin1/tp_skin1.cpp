#include "pch.h"
#include "tp_skin1.h"

xx::Shared<xx::GLTexture> Tp_skin1::Load(std::filesystem::path const& rootPath_, bool generateMipmap_, bool pngAutoPremultiplyAlpla_) {
	auto t = xx::GameBase::instance->LoadTexture(xx::U8AsString((rootPath_ / "tp_skin1.png").u8string()), pngAutoPremultiplyAlpla_);
	if (generateMipmap_) t->TryGenerateMipmap();

	this->pics_common_bg_border.Fill(t, _data_pics_common_bg_border);
	this->pics_s9.Fill(t, _data_pics_s9);
	this->pics_s9w.Fill(t, _data_pics_s9w);
	this->pics_s9wb.Fill(t, _data_pics_s9wb);
	this->pics_tab_bg.Fill(t, _data_pics_tab_bg);
	this->pics_tab_bg_border.Fill(t, _data_pics_tab_bg_border);
	return t;
};
