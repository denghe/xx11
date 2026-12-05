#pragma once
#include "pch.h"

struct SceneFramesGpu : xx::SceneBase {
	struct Clip {
		std::string title;
		std::vector<xx::Frame> frames;
		float elapsed{};
		size_t current{};
	};
	std::array<Clip, 2> clips;
	xx::Shared<xx::Node> ui;
	float frameDelay{ 1.f / 24.f };

	void Init();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged_) override;
};
