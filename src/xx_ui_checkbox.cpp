#pragma once
#include "xx_ui_checkbox.h"
#include "xx_gamebase.h"

namespace xx {

	CheckBox& CheckBox::Init(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_) {
		assert(typeId == cTypeId);
		z = z_;
		position = position_;
		anchor = anchor_;
		size = fixedSize_;
		value = value_;
		FillTrans();

		auto& states = skin->checkBox;
		auto& cfg = states.Get(this);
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

	void CheckBox::ApplyLayout() {
		if (children.len < 3) return;
		auto const& cfg = skin->checkBox.Get(this);
		auto& label = RefText();
		label.Init(z + 1, cfg.paddings.LeftBottom(), 0,
			size.y - cfg.paddings.TopBottom(), cfg.textColor, cfg.colorplus, cfg.font);
		XY imgSize{ size.y - cfg.paddings.TopBottom() };
		RefCheckMark().Init(z + 2, { size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 },
			value ? cfg.icon1 : cfg.icon0, imgSize, true, {}, RGBA8_White, cfg.colorplus);
		RefBackground().Init(z, 0, 0, size, cfg.background, cfg.colorplus);
	}

}
