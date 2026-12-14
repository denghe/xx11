#pragma once
#include "xx_ui_checkbox.h"
#include "xx_gamebase.h"

namespace xx {

	CheckBox& CheckBox::Init(int64_t z_, XY position_, XY anchor_, XY size_, bool value_, CheckBoxDefaults const& cfg) {
		return BeginInit(z_, position_, anchor_, size_, value_).SetDefaults(cfg).Commit();
	}

	CheckBox& CheckBox::BeginInit(int64_t z_, XY position_, XY anchor_, XY size_, bool value_) {
		assert(children.Empty());
		assert(IsBaseOf<CheckBox>());
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		focused = false;
		z = z_;
		position = position_;
		anchor = anchor_;
		size = size_;
		value = value_;

		auto& mark = *Make<Image>();
		mark.z = z + 1;
		mark.anchor = 0;
		mark.size = size;
		mark.color = RGBA8_White;
		return *this;
	}

	CheckBox& CheckBox::SetDefaults(CheckBoxDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		icon0 = cfg.icon0;
		icon1 = cfg.icon1;
		return SetColorplus(cfg.colorplus);
	}

	CheckBox& CheckBox::Commit() {
		assert(!children.Empty());
		FillTransRecursive();
		return *this;
	}

	CheckBox& CheckBox::SetColorplus(float v) {
		RefCheckMark().colorplus = v;
		return *this;
	}

	CheckBox& CheckBox::SetValue(bool v) {
		value = v;
		return *this;
	}

	CheckBox& CheckBox::SetValueEx(bool v) {
		auto changed = value != v;
		SetValue(v);
		// A value change alone only affects the image's frame and draw scale.
		if (lastState != GetState()) FillTransRecursive();
		else RefreshCheckMark();
		if (changed && onValueChanged) onValueChanged(v);
		return *this;
	}

	void CheckBox::Click() {
		if (!enabled) return;
		auto self = SharedFromThis(this);  // A value callback may detach the control.
		SetValueEx(!value);
		ButtonBase::Click();
	}

	void CheckBox::ApplyLayout() {
		if (children.Empty()) return;
		ApplyUIState(*this, lastState, GetState());
		RefreshCheckMark();
	}

	void CheckBox::RefreshCheckMark() {
		auto& mark = RefCheckMark();
		mark.frame = value ? icon1 : icon0;
		mark.RebuildScale();
	}

}
