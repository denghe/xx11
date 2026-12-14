#include "pch.h"
#include "game.h"
#include "scene_s9b_test.h"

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

void SceneS9BTest::Init() {
	gg.SetUIKeyboardHandler({});
	ui.Emplace()->InitRoot(gg.scale);
	ui->Make<xx::Label>()->Init(1, { -610, 365 }, { 0, .5f }, 32).SetText("S9BTest");
	ui->Make<xx::Label>()->Init(1, { -610, 330 }, { 0, .5f }, 16)
		.SetText("common_bg + common_bg_border");
	ui->Make<xx::Label>()->Init(1, { -610, 300 }, { 0, .5f }, 16).SetText("Esc: back to menu");
	struct BorderCheckBox : xx::CheckBox {
		void ApplyLayout() override {
			xx::CheckBox::ApplyLayout();
			At<xx::Label>(1).txt.colorplus = At<xx::Scale9>(2).s9.colorplus = RefCheckMark().colorplus;
		}
	};
	auto borderCheckBox = ui->Make<BorderCheckBox>();
	borderCheckBox->BeginInit(2, { -180, 355 }, gg.a5, { 160, 44 }, borderEnabled).SetDefaults(gg.uiDefaults.checkBox);
	auto const& style = gg.uiDefaults.labelButton;
	auto& mark = borderCheckBox->RefCheckMark();
	mark.z = 4;
	mark.anchor = { 1, 0 };
	mark.position = { borderCheckBox->size.x - 12, 12 };
	mark.size = 20;
	borderCheckBox->Make<xx::Label>()->Init(3, { 12, 12 }, 0, 20, style.textColor, mark.colorplus, style.font).SetText("Border");
	borderCheckBox->Make<xx::Scale9>()->Init(2, 0, 0, borderCheckBox->size, style.background, mark.colorplus);
	borderCheckBox->Commit();
	borderCheckBox->onValueChanged = [this](bool value) {
		borderEnabled = value;
		UpdateS9B();
	};
	auto sliderDefaults = gg.uiDefaults.slider;
	sliderDefaults.paddings = { 10, 12, 10, 12 };
	auto texScaleSlider = ui->Make<xx::Slider>();
	texScaleSlider->callbackWhenBlockMoving = true;
	texScaleSlider->valueToString = [](double value) { return std::format("{:.2f}", ToTexScale(value)); };
	texScaleSlider->BeginInit(2, { 230, 355 }, gg.a5, 44, 140, 300, 100,
		(texScale - minTexScale) / (maxTexScale - minTexScale)).SetDefaults(sliderDefaults).Commit();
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
	auto const& center = p._scale9_pics_s9w;
	auto const fixedSize = p.pics_s9w.Size() - XY{ (float)center.w, (float)center.h };
	for (size_t i = 0; i < bodies.size(); ++i) {
		auto& body = bodies[i];
		auto const& sample = samples[i];
		body.frame = p.pics_s9w;
		body.center = center;
		body.borderFrame = borderEnabled ? p.pics_s9wb : xx::Frame{};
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
