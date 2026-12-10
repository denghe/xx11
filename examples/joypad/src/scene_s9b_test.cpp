#include "pch.h"
#include "game.h"
#include "scene_s9b_test.h"

namespace {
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
		{ { -410, 225 }, { 32, 32 }, {  60, 165, 245, 255 }, { 155, 220, 255, 255 } },
		{ {    0, 225 }, { 112, 72 }, { 245, 110, 135, 255 }, { 255, 195, 210, 255 } },
		{ {  410, 225 }, { 300, 48 }, {  65, 200, 165, 255 }, { 165, 255, 215, 255 } },
		{ { -410,   0 }, { 76, 136 }, { 170, 110, 240, 255 }, { 220, 190, 255, 255 } },
		{ {    0,   0 }, { 192, 120 }, { 245, 170,  60, 255 }, { 255, 225, 155, 255 } },
		{ {  410,   0 }, { 320, 88 }, {  50, 190, 215, 255 }, { 165, 245, 255, 255 } },
		{ { -410,-250 }, { 160, 64 }, { 130, 195,  65, 255 }, { 215, 250, 155, 255 } },
		{ {    0,-250 }, { 240, 120 }, { 235, 125,  65, 255 }, { 255, 205, 165, 255 } },
		{ {  410,-250 }, { 288, 136 }, { 110, 135, 240, 255 }, { 195, 210, 255, 255 } }
	};
	static_assert(std::size(samples) == 9);
}

void SceneS9BTest::Init() {
	gg.SetUIKeyboardHandler({});
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { -610, 365 }, { 0, .5f }, 32).SetText("S9BTest");
	ui->Make<xx::Label>()->Init(1, { -610, 330 }, { 0, .5f }, 16)
		.SetText("common_bg + common_bg_border");
	ui->Make<xx::Label>()->Init(1, { -610, 300 }, { 0, .5f }, 16).SetText("Esc: back to menu");
	auto controlSkin = xx::MakeShared<xx::Skin>(*gg.defaultSkin);
	for (auto* cfg : { &controlSkin->slider.normal, &controlSkin->slider.highlight, &controlSkin->slider.dark }) {
		cfg->paddings = { 10, 12, 10, 12 };
		cfg->background.textureScale = cfg->bar.textureScale = cfg->block.textureScale = { 1, 1 };
	}
	for (auto* cfg : { &controlSkin->checkBox.normal, &controlSkin->checkBox.highlight, &controlSkin->checkBox.dark }) {
		cfg->paddings = { 10, 12, 10, 12 };
		cfg->background.textureScale = { 1, 1 };
	}
	auto borderCheckBox = ui->Make<xx::CheckBox>();
	borderCheckBox->SetSkin(controlSkin);
	borderCheckBox->Init(2, { -180, 355 }, gg.a5, { 160, 44 }, borderEnabled).SetText("Border");
	borderCheckBox->onValueChanged = [this](int32_t value) {
		borderEnabled = value != 0;
		UpdateS9B();
	};
	auto texScaleSlider = ui->Make<xx::Slider>();
	texScaleSlider->SetSkin(controlSkin);
	texScaleSlider->callbackWhenBlockMoving = true;
	texScaleSlider->valueToString = [](double value) { return std::format("{:.2f}", ToTexScale(value)); };
	texScaleSlider->Init(2, { 230, 355 }, gg.a5, 44, 140, 300, 100,
		(texScale - minTexScale) / (maxTexScale - minTexScale));
	texScaleSlider->RefCaption().SetText("Tex scale");
	texScaleSlider->onChanged = [this](double value) {
		texScale = ToTexScale(value);
		UpdateS9B();
	};
	for (size_t i = 0; i < std::size(samples); ++i) {
		auto const& sample = samples[i];
		sizeLabels[i] = ui->Make<xx::Label>();
		sizeLabels[i]->Init(1, sample.pos, gg.a5, 17)
			.SetText(std::format("{:.0f} x {:.0f}", sample.size.x, sample.size.y));
	}
	UpdateS9B();
}

void SceneS9BTest::UpdateS9B() {
	auto const& p = gg.tp_skin1;
	auto const& center = p._scale9_pics_common_bg;
	auto const fixedSize = p.pics_common_bg.Size() - center.to;
	for (size_t i = 0; i < bodies.size(); ++i) {
		auto& body = bodies[i];
		auto const& sample = samples[i];
		body.frame = p.pics_common_bg;
		body.center = { (uint16_t)center.from.x, (uint16_t)center.from.y,
			(uint16_t)center.to.x, (uint16_t)center.to.y };
		body.borderFrame = borderEnabled ? p.pics_common_bg_border : xx::Frame{};
		body.borderColor = sample.borderColor;
		body.pos = sample.pos * gg.scale;
		body.size = sample.size;
		body.scale = { gg.scale, gg.scale };
		body.texScale = { texScale, texScale };
		body.anchor = { 0.5f, 0.5f };
		body.color = sample.innerColor;
		body.Update();
		auto const borderScaleY = std::min(texScale, sample.size.y / fixedSize.y);
		auto const paddingY = body.borderCacheValid
			? (body.borderFrame.uvRect.h - body.frame.uvRect.h + 1) / 2 : 0;
		sizeLabels[i]->position = { sample.pos.x,
			sample.pos.y - sample.size.y * .5f - paddingY * borderScaleY - 15.f };
		sizeLabels[i]->FillTransRecursive();
	}
}

void SceneS9BTest::Draw() {
	for (auto const& body : bodies) body.Draw();
	gg.DrawNode(ui);
}

void SceneS9BTest::OnResize(bool modeChanged_) {
	if (ui) ui->Resize(gg.scale);
	UpdateS9B();
}
