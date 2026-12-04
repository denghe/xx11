#pragma once
#include "pch.h"
#include "hdr_pattern.h"

struct SceneHDR : xx::SceneBase {
	xx::Shared<xx::Node> ui, hdrPanel, patternUI;
	xx::Weak<xx::Label> fpsLabel;
	std::array<xx::Weak<xx::Label>, 9> hdrStatusLabels;
	std::array<xx::Weak<xx::Label>, 8> grayNitsLabels;
	std::array<xx::Weak<xx::Label>, 4> whiteNitsLabels;
	std::array<xx::Weak<xx::LabelButton>, 3> outputModeButtons;
	xx::Weak<xx::LabelButton> vsyncButton, patternButton;
	std::array<xx::Weak<xx::LabelButton>, 4> paperWhiteButtons;
	static constexpr std::array<float, 4> paperWhitePresets{ 80.f, 160.f, 203.f, 300.f };
	static constexpr float hdrPanelWidth{ 400.f };
	xx::DX11OutputInfo lastOutputInfo;
	HDRPattern hdrTest;
	bool hdrControlsReady{};
	bool hdrPattern{ true };
	int32_t lastFPS{ -1 };

	void Init();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged_) override;

	void UpdateHDRControls(bool force = false);
	void SetOutputMode(xx::DX11OutputMode mode);
};
