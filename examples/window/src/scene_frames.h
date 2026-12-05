#pragma once
#include "pch.h"

struct SceneFrames : xx::SceneBase {
	struct Clip {
		std::string title;
		std::vector<xx::Frame> frames;
		float elapsed{};
		size_t current{};
	};
	std::array<Clip, 2> clips;
	xx::Shared<xx::Node> ui;
	float frameDelay{ 1.f / 12.f };

	void Init();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged_) override;
};
