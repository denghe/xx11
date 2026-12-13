#pragma once
#include "xx_ui_imagebutton.h"
#include "xx_gamebase.h"

namespace xx {

	ImageButton& ImageButton::Init(int64_t z_, XY position_, XY anchor_, float borderWidth_
		, Frame frame_
		, XY fixedSize_
		, bool keepAspect_
	) {
		assert(typeId == cTypeId);
		z = z_;
		position = position_;
		anchor = anchor_;
		if (fixedSize_.IsZeroSimple()) {
			fixedSize_ = { frame_.uvRect.w, frame_.uvRect.h };
		}
		size = fixedSize_;
		borderWidth = borderWidth_;
		FillTrans();
		Make<Image>()->Init(z_ + 1, 0, 0, std::move(frame_), fixedSize_, keepAspect_);
		Make<Scale9>();
		FillTransRecursive();
		return *this;
	}

	void ImageButton::ApplyLayout() {
		if (children.len < 2) return;
		auto const& state = skin->imageButton.Get(this);
		RefIcon().colorplus = state.colorplus;
		RefBackground().Init(z, -borderWidth, 0, size + borderWidth * 2, state.background, state.colorplus);
	}

}
