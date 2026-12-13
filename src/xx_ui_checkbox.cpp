#pragma once
#include "xx_ui_checkbox.h"
#include "xx_gamebase.h"

namespace xx {

	CheckBox& CheckBox::Init(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_) {
		return BeginInit(z_, position_, anchor_, fixedSize_, value_)
			.SetDefaults(skin->checkBox).Commit();
	}

	CheckBox& CheckBox::BeginInit(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		focused = false;
		z = z_;
		position = position_;
		anchor = anchor_;
		size = fixedSize_;
		value = value_;

		auto& label = *Make<Label>();
		label.z = z + 1;
		label.anchor = 0;
		label.fontSize = size.y;
		label.color = RGBA8_White;
		auto& mark = *Make<Image>();
		mark.z = z + 2;
		mark.anchor = { 1, 0 };
		mark.position = { size.x, 0 };
		mark.size = size.y;
		mark.color = RGBA8_White;
		auto& bg = *Make<Scale9>();
		bg.z = z;
		bg.anchor = 0;
		bg.size = size;

		onClicked = [this] {
			if (!enabled) return;
			value = !value;
			FillTransRecursive();
			onValueChanged(value);
		};
		return *this;
	}

	CheckBox& CheckBox::SetDefaults(CheckBoxDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		auto h = size.y - cfg.paddings.TopBottom();
		assert(h > 0);
		auto& label = RefText();
		label.position = cfg.paddings.LeftBottom();
		label.color = cfg.textColor;
		label.colorplus = cfg.colorplus;
		label.bmf = cfg.font ? cfg.font : skin->font;
		label.fontSize = h;
		icon0 = cfg.icon0;
		icon1 = cfg.icon1;
		auto& mark = RefCheckMark();
		mark.position = { size.x - cfg.paddings.right, cfg.paddings.bottom };
		mark.size = h;
		mark.colorplus = cfg.colorplus;
		RefBackground().Set(cfg.background, cfg.colorplus);
		return *this;
	}

	CheckBox& CheckBox::Commit() {
		assert(children.len >= 3);
		RefText().RebuildGlyphs();
		FillTransRecursive();
		return *this;
	}

	CheckBox& CheckBox::SetColorplus(float v) {
		RefText().colorplus = RefCheckMark().colorplus = RefBackground().s9.colorplus = v;
		return *this;
	}

	void CheckBox::ApplyLayout() {
		if (children.len < 3) return;
		if (auto state = GetState(); state != lastState) {
			lastState = state;
			if (onStateChanged) onStateChanged(*this, state);
		}
		auto& mark = RefCheckMark();
		mark.frame = value ? icon1 : icon0;
		mark.RebuildScale();
	}

}
