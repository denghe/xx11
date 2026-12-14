#pragma once
#include "pch.h"

struct Heart {
	static constexpr int32_t cAnimCount{ 2 };
	static constexpr std::array<xx::RGBA8, 4> cColors {
		0xFFFFFF_rgb, 0xFF0000_rgb, 0xFFFF00_rgb, 0x0000FF_rgb
	};

	xx::Frame frame;
	xx::Shared<SoLoud::Wav> jumpSound;
	XY scale{};
	int32_t colorIndex{}, animIndex{};

	void ChangeColor();
	void ChangeAnim();

	int32_t _1{};
	void AnimScale();

	int32_t _2{};
	float _2x{};
	void AnimBounce();

	void Init(xx::Frame tex_, xx::Shared<SoLoud::Wav> jumpSound_);
	void Update();
	void Draw(xx::Camera const& cam);
};
