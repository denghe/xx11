#pragma once
#include "game.h"

namespace scene_ui {
	inline constexpr xx::RGBA8 accent{ 130, 220, 255, 255 };
	inline constexpr xx::RGBA8 muted{ 166, 181, 200, 255 };
	// Bitmap glyphs must keep their original pixels when the window is resized.
	inline float GalleryScale() { return std::max(1.f, gg.scale); }
	inline constexpr std::array<xx::RGBA8, 3> colors{
		xx::RGBA8{ 130, 220, 255, 255 },
		xx::RGBA8{ 255, 190, 130, 255 },
		xx::RGBA8{ 170, 240, 184, 255 }
	};
	inline xx::Shared<xx::Label> Text(xx::Node& parent, xx::XY pos, std::string_view text,
		float size = 17, xx::RGBA8 color = muted) {
		auto label = parent.Make<xx::Label>();
		label->Init(10, pos, gg.a7, std::max(size, float(gg.font0->fontSize)), color);
		if (!text.empty()) label->SetText(text);
		return label;
	}
	// Card-local origin is its top-left; examples live below y=-78, above y=-218.
	inline xx::Shared<xx::Node> Card(xx::Node& page, int32_t slot,
		std::string_view title, std::string_view description) {
		auto card = page.Make<xx::Node>();
		card->Init(0, { slot % 2 ? 148.f : -344.f, slot / 2 ? -20.f : 246.f });
		card->Make<xx::Image>()->Init(1, 0, gg.a7, gg.tp_base.ui_dot, { 460, 238 }, false,
			xx::ImageRadians::Zero, { 26, 35, 49, 255 });
		card->Make<xx::Image>()->Init(2, 0, gg.a7, gg.tp_base.ui_dot, { 3, 42 }, false,
			xx::ImageRadians::Zero, accent);
		Text(*card, { 20, -18 }, title, 21, accent);
		Text(*card, { 20, -50 }, description, 16);
		return card;
	}
	inline xx::Shared<xx::Skin> CompactSkin() {
		auto skin = xx::MakeShared<xx::Skin>(*gg.defaultSkin);
		constexpr xx::Paddings paddings{ 12, 18, 12, 18 };
		auto compact = [&](auto& states) {
			states.normal.paddings = states.highlight.paddings = states.dark.paddings = paddings;
		};
		compact(skin->labelButton);
		compact(skin->imageLabelButton);
		skin->checkBox.paddings = paddings;
		compact(skin->dropDownList);
		compact(skin->dropDownListItem);
		skin->slider.paddings = paddings;
		compact(skin->textInput);
		return skin;
	}
	inline xx::Shared<xx::LabelButton> Action(xx::Node& parent, xx::XY pos,
		std::string_view text, std::function<void()> onClick) {
		auto button = parent.Make<xx::LabelButton>();
		button->SetSkin(CompactSkin());
		button->Init(20, pos, gg.a7, 18).SetTextFTR(text).onClicked = std::move(onClick);
		return button;
	}
	template<typename T>
	void State(T& control, bool enabled, bool selected = false) {
		control.selected = selected;
		control.SetEnabledRecursive(enabled);
		control.FillTransRecursive();
	}
}
