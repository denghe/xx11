#pragma once
#include "pch.h"
#include "monster.h"

struct SceneContent : xx::SceneBase {
	struct {
		xx::Frame heart;	// pixel: 29 * 24
		xx::Frame tiled9;	// pixel: 32*9 * 32
	} pics;
	struct {
		xx::Shared<SoLoud::Wav> bgm1;
		xx::Shared<SoLoud::Wav> heart_jump;
	} wavs;

	xx::Shared<xx::Node> ui;
	xx::Weak<xx::Label> fpsLabel;
	xx::Weak<xx::LabelButton> backButton;
	int32_t lastFPS{ -1 };
	xx::Camera cam;
	xx::Shared<Monster> heart;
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
