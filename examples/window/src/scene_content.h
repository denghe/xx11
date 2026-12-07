#pragma once
#include "pch.h"
#include "heart.h"

struct SceneContent : xx::SceneBase {
	xx::Shared<xx::Node> ui;
	xx::Weak<xx::Label> fpsLabel;
	xx::Weak<xx::LabelButton> backButton;
	int32_t lastFPS{ -1 };
	xx::Camera cam;
	xx::Shared<Heart> heart;
	xx::Shared<xx::GLTiledTexture> tiledData;
	xx::Rnd rnd;
	float tiledBGScale{ 1.f };
	XY bgOffset{};
	bool bgChanged{};

	~SceneContent() override;
	void Init();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void GenTiledBG();
};
