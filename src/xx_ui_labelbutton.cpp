#pragma once
#include "xx_ui_labelbutton.h"
#include "xx_gamebase.h"

namespace xx {

	// step1
	LabelButton& LabelButton::Init(int64_t z_, XY position_, XY anchor_
		, float fontSize_, XY fixedSize_
	) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		focused = false;
		z = z_;
		position = position_;
		anchor = anchor_;
		fixedSize = fixedSize_;
		fontSize = fontSize_;

		auto& states = skin->labelButton;
		auto& cfg = states.Get(this);
		if (fixedSize_.x > 0 || fixedSize_.y > 0) {
			assert(fontSize_ == 0);
			fontSize_ = fixedSize.y - cfg.paddings.TopBottom();
		}
		else {
			assert(fontSize_ > 0);
		}
		Make<Label>()->Init(z + 1, cfg.paddings.LeftBottom(), 0, fontSize_, RGBA8_White, cfg.colorplus, cfg.font);
		textPadding = cfg.paddings.LeftBottom();
		Make<Scale9>();
		return *this;
	}

	void LabelButton::ApplyLayout() {
		if (children.len < 2) return;
		assert(children.len == 2);
		auto const& cfg = skin->labelButton.Get(this);
		auto& label = RefText();
		auto textSize = fontSize > 0 ? fontSize : fixedSize.y - cfg.paddings.TopBottom();
		auto textPosition = label.position - textPadding + cfg.paddings.LeftBottom();
		textPadding = cfg.paddings.LeftBottom();
		label.Init(z + 1, textPosition, label.anchor, textSize, cfg.textColor, cfg.colorplus, cfg.font);
		if (fixedSize.x > 0) size = fixedSize;
		else size = label.scale * label.size + cfg.paddings.Total();
		RefBackground().Init(z, 0, 0, size, cfg.background, cfg.colorplus);
	}
}
