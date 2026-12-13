#pragma once
#include "pch.h"

struct SceneSettings : xx::SceneBase {
	xx::Frame background;
	xx::Shared<xx::GLTexture> atlas;
	xx::Shared<xx::Node> ui, dialog;
	xx::Shared<xx::Label> fps;

	void Init();
	void BuildPanel();
	void ShowDialog(std::u32string_view title, std::u32string_view message);
	void CloseDialog();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged_) override;
};
