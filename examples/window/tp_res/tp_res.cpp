#include "pch.h"
#include "tp_res.h"

xx::Shared<xx::GLTexture> Tp_res::Load(std::filesystem::path const& rootPath_, bool generateMipmap_, bool pngAutoPremultiplyAlpla_) {
	auto t = xx::GameBase::instance->LoadTexture(xx::U8AsString((rootPath_ / "tp_res.png").u8string()), pngAutoPremultiplyAlpla_);
	if (generateMipmap_) t->TryGenerateMipmap();

	this->pics_damage_numbers.Fill(t, _data_pics_damage_numbers);
	this->pics_heart.Fill(t, _data_pics_heart);
	return t;
};
