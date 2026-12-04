#pragma once
#include "pch.h"
#include "hdr_pattern.h"

struct Sprite {
	xx::Frame frame;
	XY pos{};
};

struct Monster;
struct Game : xx::GameSceneBase {
	static constexpr float cFps{ 120 };
	static constexpr float cDelta{ 1.f / cFps };

	struct {
		xx::Frame heart;	// pixel: 29 * 24
		xx::Frame tiled9;	// pixel: 32*9 * 32
	} pics;
	struct {
		xx::Shared<SoLoud::Wav> bgm1;
		xx::Shared<SoLoud::Wav> heart_jump;
	} wavs;

	xx::Shared<xx::Node> ui, sceneUI, hdrPanel, patternUI;
	xx::Weak<xx::Label> fpsLabel;
	std::array<xx::Weak<xx::Label>, 9> hdrStatusLabels;
	std::array<xx::Weak<xx::Label>, 8> grayNitsLabels;
	std::array<xx::Weak<xx::Label>, 4> whiteNitsLabels;
	std::array<xx::Weak<xx::LabelButton>, 3> outputModeButtons;
	xx::Weak<xx::LabelButton> vsyncButton;
	xx::Weak<xx::LabelButton> patternButton;
	std::array<xx::Weak<xx::LabelButton>, 4> paperWhiteButtons;
	static constexpr std::array<float, 4> paperWhitePresets{ 80.f, 160.f, 203.f, 300.f };
	static constexpr float hdrPanelWidth{ 400.f };
	xx::DX11OutputInfo lastOutputInfo;
	HDRPattern hdrTest;
	bool hdrControlsReady{};
	bool hdrPattern{};	// --test starts with the steady pattern instead of the original scene
	double runSeconds{};
	float runStartTime{};
	bool runClockStarted{};
	
	xx::Camera cam;
	xx::Shared<Monster> heart;

	xx::Shared<xx::GLTiledTexture> tiledData;
	xx::Rnd rnd;
	float tiledBGScale{ 1.f };

	XY bgOffset{};
	bool bgChanged{};

	float t{};	// for sound play

	void Init() override;
	void GLInit() override;
	void Update() override;
	void Delay() override;
	void Stat() override;
	void OnResize(bool modeChanged_) override;

	void GenTiledBG();
	void UpdateHDRControls(bool force = false);
	void SetOutputMode(xx::DX11OutputMode mode);
};
extern Game gg;
