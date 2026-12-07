#pragma once
#include "xx_ui_checkbox.h"
#include "xx_ui_image.h"
#include "xx_ui_scale9.h"
#include "xx_gamebase.h"

namespace xx {

	CheckBox& CheckBox::Init(int32_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_) {
		assert(typeId == cTypeId);
		z = z_;
		position = position_;
		anchor = anchor_;
		size = fixedSize_;
		value = value_;
		FillTrans();

		auto& states = skin->checkBox;
		auto& cfg = states.Get(enabled, selected || focused);
		auto fontSize = size.y - cfg.paddings.TopBottom();
		Make<Label>()->Init(z + 1, cfg.paddings.LeftBottom(), 0, fontSize, RGBA8_White, cfg.colorplus, cfg.font);
		auto imgSize = XY{ size.y - cfg.paddings.TopBottom() };
		assert(imgSize.x > 0 && imgSize.y > 0);
		Make<Image>()->Init(z + 2, { size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 }, value ? cfg.icon1 : cfg.icon0, imgSize);
		Make<Scale9>();
		FillTransRecursive();

		onClicked = [this] {
			if (!enabled) return;
			value = !value;
			FillTransRecursive();
			onValueChanged(value);
		};
		return *this;
	}

}
