#pragma once
#include "pch.h"

struct SceneMenu : xx::SceneBase {
	xx::Shared<xx::Node> ui;

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
};
