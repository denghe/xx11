#include "pch.h"
#include "game.h"
#include "scene_s9.h"
#include "scene_menu.h"

namespace {
	struct S9Sample {
		XY pos;
		XY size;
		XY scale;
		XY texScale{ 1.f };
		XY anchor;
		float radians;
		float colorplus;
		xx::RGBA8 color;
		char const* label;
	};

	constexpr S9Sample samples[]{
		{ { -500, 140 }, { 140, 72 }, { 1, 1 }, { 1, 1 }, { 0.5f, 0.5f }, 0, 1, xx::RGBA8_White, "Base size" },
		{ { -250, 140 }, { 250, 72 }, { 1, 1 }, { 1, 1 }, { 0.5f, 0.5f }, 0, 1, xx::RGBA8_Red, "Wide stretch" },
		{ {    0, 140 }, { 100, 150 }, { 1, 1 }, { 1, 1 }, { 0.5f, 0.5f }, 0, 1, xx::RGBA8_Green, "Tall stretch" },
		{ {  250, 140 }, { 3, 3 }, { 12, 12 }, { 1, 1 }, { 0.5f, 0.5f }, 0, 1, xx::RGBA8_Yellow, "Tiny target x12" },
		{ {  500, 140 }, { 200, 90 }, { 0.5f, 0.5f }, { 1, 1 }, { 0.5f, 0.5f }, 0, 1, xx::RGBA8_Blue, "Overall scale 0.5" },
		{ { -500,-165 }, { 180, 90 }, { 1, 1 }, { 1, 1 }, { 0.15f, 0.8f }, 0, 1, xx::RGBA8_White, "Anchor (0.15, 0.8)" },
		{ { -250,-165 }, { 180, 90 }, { 1.2f, 0.8f }, { 1, 1 }, { 0.5f, 0.5f }, 0, 1, { 180, 255, 100, 255 }, "Nonuniform scale" },
		{ {    0,-165 }, { 180, 90 }, { 1, 1 }, { 1, 1 }, { 0.5f, 0.5f }, 0.5235988f, 0.65f, { 255, 170, 220, 255 }, "Rotate 30 / colorplus 0.65" },
		{ {  250,-165 }, { 180, 90 }, { 1, 1 }, { 3, 2 }, { 0.5f, 0.5f }, 0, 1, { 255, 220, 160, 255 }, "Tex scale x3 / y2" },
		{ {  500,-165 }, { 60, 30 }, { 3, 3 }, { 1, 1 }, { 0.5f, 0.5f }, 0, 1, { 180, 220, 255, 255 }, "Scale 3 / size x3" }
	};
	static_assert(std::size(samples) == 10);
}

void SceneS9::Init() {
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { 0, 350 }, gg.a5, 36).SetText("S9 scale-nine test");
	ui->Make<xx::Label>()->Init(1, { 0, 315 }, gg.a5, 18).SetText("Frame: ui_s9 (6x6), center: (2,2) to (4,4)");
	for (auto const& sample : samples) {
		float labelY = sample.pos.y > 0 ? 35.f : -270.f;
		ui->Make<xx::Label>()->Init(1, { sample.pos.x, labelY }, gg.a8, 17).SetText(sample.label);
	}
	ui->Make<xx::Label>()->Init(1, { 0, -365 }, gg.a5, 18).SetText("Esc: back to menu");
	UpdateS9();
}

void SceneS9::UpdateS9() {
	auto const& source = gg.tp_base.ui_s9;
	for (size_t i = 0; i < sprites.size(); ++i) {
		auto& s = sprites[i];
		auto const& p = samples[i];
		s.frame.tex = source.tex;
		s.frame.uvRect = source.uvRect;
		s.center = { 2, 2, 2, 2 };
		s.pos = p.pos * gg.scale;
		s.size = p.size;
		s.scale = p.scale * gg.scale;
		s.texScale = p.texScale;
		s.anchor = p.anchor;
		s.radians = p.radians;
		s.colorplus = p.colorplus;
		s.color = p.color;
		s.Update();
	}
}

void SceneS9::Draw() {
	for (auto const& s : sprites) s.Draw();
	auto& line = gg.Line();
	float markerRadius = 8.f * gg.scale;
	float centerRadius = 3.f * gg.scale;
	for (auto const& s : sprites) {
		line.DrawRect(s.pos - markerRadius, markerRadius * 2.f, xx::RGBA8_Black);
		line.DrawRect(s.pos - centerRadius, centerRadius * 2.f, xx::RGBA8_White);
	}
	gg.DrawNode(ui);
}

void SceneS9::OnResize(bool modeChanged_) {
	if (ui) ui->Resize(gg.scale);
	UpdateS9();
}
