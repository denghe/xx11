#pragma once
#include "pch.h"

// Solid rect that shows a color over a checkerboard, so alpha is visible.
struct ColorSample : xx::Node {
	static constexpr uint32_t cTypeId{ xx::Node::cTypeId };

	xx::Frame frame;
	xx::RGBA8 color{ xx::RGBA8_White };
	xx::RGBA8 checkerColor0{ 255, 255, 255, 255 }, checkerColor1{ 204, 204, 204, 255 };
	float checkerSize{ 10.f };

	void Draw() override;
};

struct SceneColorPicker : xx::SceneBase {
	static constexpr int32_t cPanelCount{ 3 };

	struct PanelState {
		xx::Weak<xx::ColorPicker> picker;
		xx::Weak<xx::Label> hex, hsv;
		xx::Weak<ColorSample> sample;
	};

	xx::Shared<xx::Node> ui;
	std::array<PanelState, cPanelCount> panels;
	xx::Weak<xx::Label> status;
	int32_t events{};

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void SetStatus(std::string_view text);
	void Refresh(int32_t index);
};
