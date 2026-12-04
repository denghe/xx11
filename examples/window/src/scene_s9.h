#pragma once
#include "pch.h"

struct SceneS9 : xx::SceneBase {
	std::array<xx::S9, 10> sprites;
	xx::Shared<xx::Node> ui;

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void UpdateS9();
};
