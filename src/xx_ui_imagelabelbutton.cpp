#pragma once
#include "xx_ui_imagelabelbutton.h"
#include "xx_ui_image.h"
#include "xx_gamebase.h"

namespace xx {

	ImageLabelButton& ImageLabelButton::Init(int32_t z_, XY position_, XY anchor_
		, float fontSize_, float marginLeft_, XY fixedSize_
	) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		focused = false;
		z = z_;
		position = position_;
		anchor = anchor_;
		fontSize = fontSize_;
		marginLeft = marginLeft_;
		autoMarginLeft = marginLeft_ == 0;
		fixedSize = fixedSize_;

		auto& states = GameBase::instance->defaultSkin->imageLabelButton;
		auto& cfg = selected || focused ? states.highlight : states.normal;
		if (fixedSize.x > 0 || fixedSize.y > 0) {
			assert(fontSize == 0);
		}
		else {
			assert(fontSize > 0);
		}
		Make<Label>()->SetFont(cfg.font);
		Make<Image>();
		Make<Scale9>();
		return *this;
	}

	ImageLabelButton& ImageLabelButton::operator()(Frame frame_, XY fixedSize_, XY offset_, bool keepAspect_) {
		At<Image>(1).Init(z + 2, offset_, 0.5f, std::move(frame_), fixedSize_, keepAspect_);
		if (autoMarginLeft) {
			auto& states = GameBase::instance->defaultSkin->imageLabelButton;
			auto& cfg = selected || focused ? states.highlight : states.normal;
			marginLeft = offset_.x + fixedSize_.x * 0.5f + cfg.paddings.top;
		}
		return *this;
	}

}
