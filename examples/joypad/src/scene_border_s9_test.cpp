#include "pch.h"
#include "game.h"
#include "scene_border_s9_test.h"

namespace {
	struct Sample {
		XY pos;
		XY size;
		xx::RGBA8 innerColor;
		xx::RGBA8 borderColor;
	};

	constexpr Sample samples[]{
		{ { -410, 205 }, { 32, 32 }, {  60, 165, 245, 255 }, { 155, 220, 255, 255 } },
		{ {    0, 205 }, { 112, 72 }, { 245, 110, 135, 255 }, { 255, 195, 210, 255 } },
		{ {  410, 205 }, { 300, 48 }, {  65, 200, 165, 255 }, { 165, 255, 215, 255 } },
		{ { -410,  -5 }, { 76, 136 }, { 170, 110, 240, 255 }, { 220, 190, 255, 255 } },
		{ {    0,  -5 }, { 192, 120 }, { 245, 170,  60, 255 }, { 255, 225, 155, 255 } },
		{ {  410,  -5 }, { 320, 88 }, {  50, 190, 215, 255 }, { 165, 245, 255, 255 } },
		{ { -410,-220 }, { 160, 64 }, { 130, 195,  65, 255 }, { 215, 250, 155, 255 } },
		{ {    0,-220 }, { 240, 120 }, { 235, 125,  65, 255 }, { 255, 205, 165, 255 } },
		{ {  410,-220 }, { 288, 136 }, { 110, 135, 240, 255 }, { 195, 210, 255, 255 } }
	};
	static_assert(std::size(samples) == 9);

	constexpr xx::UVRect CenterRect(xx::FromTo<XY> const& center) {
		return { (uint16_t)center.from.x, (uint16_t)center.from.y,
			(uint16_t)center.to.x, (uint16_t)center.to.y };
	}
}

void SceneBorderS9Test::Init() {
	gg.SetUIKeyboardHandler({});
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 350 }, gg.a5, 36).SetText("BorderS9Test");
	ui->Make<xx::Label>()->Init(1, { 0, 310 }, gg.a5, 18)
		.SetText("common_bg + common_bg_border");
	for (auto const& sample : samples) {
		auto labelY = sample.pos.y - (sample.pos.y > 0 ? 95.f : 110.f);
		ui->Make<xx::Label>()->Init(1, { sample.pos.x, labelY }, gg.a5, 17)
			.SetText(std::format("{:.0f} x {:.0f}", sample.size.x, sample.size.y));
	}
	ui->Make<xx::Label>()->Init(1, { 0, -375 }, gg.a5, 18).SetText("Esc: back to menu");
	UpdateS9();
}

void SceneBorderS9Test::UpdateS9() {
	auto const& p = gg.tp_skin1;
	// The border frame has 26 more pixels on every side (84 vs 32).
	// Add that fixed padding, so both layers' 2x2 stretch regions coincide.
	auto const padding = p.pics_common_bg_border.Size() - p.pics_common_bg.Size();
	for (size_t i = 0; i < bodies.size(); ++i) {
		auto& body = bodies[i];
		auto const& sample = samples[i];
		auto configure = [&](xx::S9& s, xx::Frame const& frame, xx::UVRect center,
			XY size, xx::RGBA8 color) {
			s.frame = frame;
			s.center = center;
			s.pos = sample.pos * gg.scale;
			s.size = size;
			s.scale = { gg.scale, gg.scale };
			s.texScale = { 1, 1 };
			s.anchor = { 0.5f, 0.5f };
			s.color = color;
			s.Update();
		};
		configure(body.border, p.pics_common_bg_border, CenterRect(p._scale9_pics_common_bg_border),
			sample.size + padding, sample.borderColor);
		configure(body.inner, p.pics_common_bg, CenterRect(p._scale9_pics_common_bg),
			sample.size, sample.innerColor);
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
