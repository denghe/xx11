#pragma once
#include "pch.h"

struct SceneBorderS9Test : xx::SceneBase {
	struct Body {
		xx::S9 border;
		xx::S9 inner;
	};
	std::array<Body, 9> bodies;
	xx::Shared<xx::Node> ui;

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void UpdateS9();
};
