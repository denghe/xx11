#pragma once
#include "pch.h"

struct SceneS9BTest : xx::SceneBase {
	std::array<xx::S9B, 9> bodies;
	std::array<xx::Shared<xx::Label>, 9> sizeLabels;
	xx::Shared<xx::Node> ui;
	float texScale{ 1.f };
	bool borderEnabled{ true };

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void UpdateS9B();
};
