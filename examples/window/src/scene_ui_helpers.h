#pragma once
#include "game.h"

namespace scene_ui {
	inline constexpr auto accent = 0x82DCFF_rgb;
	inline constexpr auto muted = 0xA6B5C8_rgb;
	inline constexpr auto canvasColor = 0x0F1621_rgb;
	inline constexpr auto panelColor = 0x1A2331_rgb;
	// Bitmap glyphs must keep their original pixels when the window is resized.
	inline float GalleryScale() { return std::max(1.f, gg.scale); }
	inline constexpr std::array colors{ accent, 0xFFBE82_rgb, 0xAAF0B8_rgb };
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
			xx::ImageRadians::Zero, panelColor);
		card->Make<xx::Image>()->Init(2, 0, gg.a7, gg.tp_base.ui_dot, { 3, 42 }, false,
			xx::ImageRadians::Zero, accent);
		Text(*card, { 20, -18 }, title, 21, accent);
		Text(*card, { 20, -50 }, description, 16);
		return card;
	}
	template<typename T>
	T Compact(T cfg) {
		cfg.paddings = { 12, 18, 12, 18 };
		return cfg;
	}
	inline xx::UIDefaults CompactListDefaults() {
		xx::UIDefaults cfg;
		cfg.font = gg.uiDefaults.font;
		cfg.dropDownList = Compact(gg.uiDefaults.dropDownList);
		cfg.dropDownListItem = Compact(gg.uiDefaults.dropDownListItem);
		cfg.scrollView = gg.uiDefaults.scrollView;
		return cfg;
	}
	inline xx::Shared<xx::LabelButton> Action(xx::Node& parent, xx::XY pos,
		std::string_view text, std::function<void()> onClick) {
		auto button = parent.Make<xx::LabelButton>();
		button->Init(20, pos, gg.a7, 18, text, Compact(gg.uiDefaults.labelButton)).onClicked = std::move(onClick);
		return button;
	}
	inline auto CheckBoxRow(xx::Node& parent, int64_t z, xx::XY pos, xx::XY anchor, xx::XY size,
		bool value, std::string_view text, xx::LabelButtonDefaults const& style) {
		struct Row : xx::CheckBox {
			void ApplyLayout() override {
				xx::CheckBox::ApplyLayout();
				if (children.len < 3) return;
				At<xx::Label>(1).txt.colorplus = At<xx::Scale9>(2).s9.colorplus = RefCheckMark().colorplus;
			}
		};
		auto box = parent.Make<Row>();
		box->BeginInit(z, pos, anchor, size, value).SetDefaults(gg.uiDefaults.checkBox);
		auto h = size.y - style.paddings.TopBottom();
		assert(h > 0);
		auto& mark = box->RefCheckMark();
		mark.z = z + 2;
		mark.anchor = { 1, 0 };
		mark.position = { size.x - style.paddings.right, style.paddings.bottom };
		mark.size = h;
		box->Make<xx::Label>()->Init(z + 1, style.paddings.LeftBottom(), 0, h, style.textColor, 1, style.font).SetText(text);
		box->Make<xx::Scale9>()->Init(z, 0, 0, size, style.background);
		box->Commit();
		return box;
	}
	template<typename T>
	void State(T& control, bool enabled, bool selected = false) {
		control.selected = selected;
		control.SetEnabledRecursive(enabled);
		control.FillTransRecursive();
	}
}
