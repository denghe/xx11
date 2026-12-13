#pragma once
#include "xx_ui_checkbox.h"
#include "xx_gamebase.h"

namespace xx {

	CheckBox& CheckBox::Init(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_) {
		BeginInit(z_, position_, anchor_, fixedSize_, value_);
		followDefaults = true;
		return Commit();
	}

	CheckBox& CheckBox::BeginInit(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		followDefaults = false;
		wasFocused = false;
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
		auto h = size.y - cfg.paddings.TopBottom();
		assert(h > 0);
		auto& label = RefText();
		label.position = cfg.paddings.LeftBottom();
		label.color = cfg.textColor;
		label.colorplus = cfg.colorplus;
		auto const& font = cfg.font ? cfg.font : skin->font;
		if (label.bmf != font || label.fontSize != h) {
			label.bmf = font;
			label.fontSize = h;
			label.RebuildGlyphs();
		}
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
		if (!followDefaults) RefText().RebuildGlyphs();
		FillTransRecursive();
		return *this;
	}

	void CheckBox::ApplyLayout() {
		if (children.len < 3) return;
		if (followDefaults) {
			SetDefaults(skin->checkBox.Get(this));
			RefText().z = z + 1;
			RefCheckMark().z = z + 2;
			RefBackground().z = z;
			RefBackground().size = size;
		}
		else if (focused != wasFocused) {
			wasFocused = focused;
			if (onFocusChanged) onFocusChanged(*this);
		}
		auto& mark = RefCheckMark();
		mark.frame = value ? icon1 : icon0;
		mark.RebuildScale();
	}

}
