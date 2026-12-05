#pragma once
#include "xx_ui_labelbutton.h"
#include "xx_gamebase.h"

namespace xx {

	// step1
	LabelButton& LabelButton::Init(int32_t z_, XY position_, XY anchor_
		, float fontSize_, XY fixedSize_
	) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		focused = false;
		z = z_;
		position = position_;
		anchor = anchor_;
		fixedSize = fixedSize_;

		auto& skin = *GameBase::instance->defaultSkin;
		auto& cfg = selected || focused ? skin.cfg_s9_button_highlight : skin.cfg_s9_button_normal;
		if (fixedSize_.x > 0 || fixedSize_.y > 0) {
			assert(fontSize_ == 0);
			fontSize_ = size.y - cfg.paddings.TopBottom();
		}
		else {
			assert(fontSize_ > 0);
		}
		Make<Label>()->Init(z + 1, cfg.paddings.LeftBottom(), 0, fontSize_);
		Make<Scale9>();
		return *this;
	}
}
