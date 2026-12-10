#pragma once
#include "pch.h"

struct SceneBorderS9Test : xx::SceneBase {
	struct Body {
		xx::S9 border;
		xx::S9 inner;
	};
	std::array<Body, 9> bodies;
	std::array<xx::Shared<xx::Label>, 9> sizeLabels;
	xx::Shared<xx::Node> ui;
	float texScale{ 1.f };

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void UpdateS9();
};
