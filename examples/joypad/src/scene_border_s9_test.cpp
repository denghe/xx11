#include "pch.h"
#include "game.h"
#include "scene_border_s9_test.h"

namespace {
	using namespace xx::literals;

	constexpr double minTexScale{ 0.1 }, maxTexScale{ 2.0 };

	constexpr float ToTexScale(double value) {
		return static_cast<float>(minTexScale + value * (maxTexScale - minTexScale));
	}

	struct Sample {
		XY pos;
		XY size;
		xx::RGBA8 innerColor;
		xx::RGBA8 borderColor;
	};

	constexpr Sample samples[]{
		{ { -410, 225 }, {  32,  32 }, 0x3CA5F5_rgb, 0x9BDCFF_rgb },
		{ {    0, 225 }, { 112,  72 }, 0xF56E87_rgb, 0xFFC3D2_rgb },
		{ {  410, 225 }, { 300,  48 }, 0x41C8A5_rgb, 0xA5FFD7_rgb },
		{ { -410,   0 }, {  76, 136 }, 0xAA6EF0_rgb, 0xDCBEFF_rgb },
		{ {    0,   0 }, { 192, 120 }, 0xF5AA3C_rgb, 0xFFE19B_rgb },
		{ {  410,   0 }, { 320,  88 }, 0x32BED7_rgb, 0xA5F5FF_rgb },
		{ { -410,-250 }, { 160,  64 }, 0x82C341_rgb, 0xD7FA9B_rgb },
		{ {    0,-250 }, { 240, 120 }, 0xEB7D41_rgb, 0xFFCDA5_rgb },
		{ {  410,-250 }, { 288, 136 }, 0x6E87F0_rgb, 0xC3D2FF_rgb }
	};
	static_assert(std::size(samples) == 9);
}

void SceneBorderS9Test::Init() {
	gg.SetUIKeyboardHandler({});
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { -610, 365 }, { 0, .5f }, 32).SetText("BorderS9Test");
	ui->Make<xx::Label>()->Init(1, { -610, 330 }, { 0, .5f }, 16)
		.SetText("common_bg + common_bg_border");
	auto sliderDefaults = gg.uiDefaults.slider;
	sliderDefaults.paddings = { 10, 12, 10, 12 };
	auto slider = ui->Make<xx::Slider>();
	slider->callbackWhenBlockMoving = true;
	slider->valueToString = [](double value) { return std::format("{:.2f}", ToTexScale(value)); };
	slider->BeginInit(2, { 230, 355 }, gg.a5, 44, 140, 300, 100,
		(texScale - minTexScale) / (maxTexScale - minTexScale)).SetDefaults(sliderDefaults).Commit();
	slider->RefCaption().SetText("Tex scale");
	slider->onChanged = [this](double value) {
		texScale = ToTexScale(value);
		UpdateS9();
	};
	for (size_t i = 0; i < std::size(samples); ++i) {
		auto const& sample = samples[i];
		sizeLabels[i] = ui->Make<xx::Label>();
		sizeLabels[i]->Init(1, sample.pos, gg.a5, 17)
			.SetText(std::format("{:.0f} x {:.0f}", sample.size.x, sample.size.y));
	}
	ui->Make<xx::Label>()->Init(1, { 610, 310 }, { 1, .5f }, 16).SetText("Esc: back to menu");
	UpdateS9();
}

void SceneBorderS9Test::UpdateS9() {
	auto const& p = gg.tp_skin1;
	// The border frame has 26 more pixels on every side (84 vs 32).
	auto const padding = p.pics_common_bg_border.Size() - p.pics_s9w.Size();
	auto const fixedSize = p.pics_s9w.Size()
		- XY{ (float)p._scale9_pics_s9w.w, (float)p._scale9_pics_s9w.h };
	for (size_t i = 0; i < bodies.size(); ++i) {
		auto& body = bodies[i];
		auto const& sample = samples[i];
		// Match the inner layer's actual border scale, including S9's small-size clamp.
		// Both layers then have the same stretch region even when it collapses to zero.
		auto const borderScale = XY{ std::min(texScale, sample.size.x / fixedSize.x),
			std::min(texScale, sample.size.y / fixedSize.y) };
		auto const borderSize = sample.size + padding * borderScale;
		auto configure = [&](xx::S9& s, xx::Frame const& frame, xx::UVRect center,
			XY size, xx::RGBA8 color) {
			s.frame = frame;
			s.center = center;
			s.pos = sample.pos * gg.scale;
			s.size = size;
			s.scale = { gg.scale, gg.scale };
			s.texScale = { texScale, texScale };
			s.anchor = { 0.5f, 0.5f };
			s.color = color;
			s.Update();
		};
		configure(body.border, p.pics_s9wb, p._scale9_pics_s9wb,
			borderSize, sample.borderColor);
		configure(body.inner, p.pics_s9w, p._scale9_pics_s9w,
			sample.size, sample.innerColor);
		sizeLabels[i]->position = { sample.pos.x, sample.pos.y - borderSize.y * .5f - 15.f };
		sizeLabels[i]->FillTransRecursive();
	}
}

void SceneBorderS9Test::Draw() {
	for (auto const& body : bodies) {
		// Cover the border artwork's inner overlap with the matching fill.
		body.border.Draw();
		body.inner.Draw();
	}
	gg.DrawNode(ui);
}

void SceneBorderS9Test::OnResize(bool modeChanged_) {
	if (ui) ui->Resize(gg.scale);
	UpdateS9();
}
