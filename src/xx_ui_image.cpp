#pragma once
#include "xx_ui_image.h"
#include "xx_gamebase.h"

namespace xx {

	Image& Image::Init(int64_t z_, XY position_, XY anchor_
		, Frame frame_
		, XY fixedSize_
		, bool keepAspect_
		, ImageRadians radians_
		, RGBA8 color_
		, float colorplus_) {
		assert(typeId == cTypeId);
		z = z_;
		position = position_;
		anchor = anchor_;
		if (fixedSize_.IsZeroSimple()) {
			fixedSize_ = { frame_.uvRect.w, frame_.uvRect.h };
		}
		size = fixedSize_;
		frame = std::move(frame_);
		radians = float(M_PI) * 0.5f * (int32_t)radians_;
		color = color_;
		colorplus = colorplus_;

		RebuildScale(keepAspect_);
		FillTrans();
		return *this;
	}

	void Image::RebuildScale(bool keepAspect_) {
		if (!frame.uvRect.w || !frame.uvRect.h) {
			fixedScale = 0;
			return;
		}
		fixedScale = { size.x / frame.uvRect.w, size.y / frame.uvRect.h };
		if (keepAspect_) fixedScale = std::min(fixedScale.x, fixedScale.y);
	}

	void Image::Draw() {
		if (!frame.tex) return;
		GameBase::instance->Quad().Draw(*frame.tex, frame.uvRect, worldMinXY, 0
			, worldScale * fixedScale, radians, colorplus, { color.r, color.g, color.b, (uint8_t)(color.a * alpha) });
	}

}
