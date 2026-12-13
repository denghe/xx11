#pragma once
#include "xx_ui_imagelabelbutton.h"
#include "xx_gamebase.h"

namespace xx {

	ImageLabelButton& ImageLabelButton::Init(int64_t z_, XY position_, XY anchor_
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

		auto& states = skin->imageLabelButton;
		auto& cfg = states.Get(this);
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

	void ImageLabelButton::ApplyLayout() {
		if (children.len < 3) return;
		auto const& cfg = skin->imageLabelButton.Get(this);
		RefIcon().colorplus = cfg.colorplus;
		if (autoMarginLeft) {
			auto& image = RefIcon();
			marginLeft = image.position.x + image.size.x * 0.5f + cfg.paddings.top;
		}
		auto& label = RefText();
		auto textSize = fontSize > 0 ? fontSize : fixedSize.y - cfg.paddings.TopBottom();
		label.Init(z + 1, { marginLeft, cfg.paddings.bottom }, label.anchor, textSize, cfg.textColor, cfg.colorplus, cfg.font);
		if (fixedSize.x > 0) size = fixedSize;
		else size = label.scale * label.size + cfg.paddings.RightTopBottom() + XY{ marginLeft, 0 };
		RefBackground().Init(z, 0, 0, size, cfg.background, cfg.colorplus);
	}

	ImageLabelButton& ImageLabelButton::SetIcon(Frame frame_, XY fixedSize_, XY offset_, bool keepAspect_) {
		auto& states = skin->imageLabelButton;
		auto& cfg = states.Get(this);
		RefIcon().Init(z + 2, offset_, 0.5f, std::move(frame_), fixedSize_, keepAspect_, {}, RGBA8_White, cfg.colorplus);
		if (autoMarginLeft) {
			marginLeft = offset_.x + fixedSize_.x * 0.5f + cfg.paddings.top;
		}
		return *this;
	}

}
