#include "xx_ui_image.h"
#include "xx_gamebase.h"

#include <cmath>
#include <numbers>

namespace xx {

	Image& Image::Init(int64_t z_, XY position_, XY anchor_
		, Frame frame_
		, XY fixedSize_
		, bool keepAspect_
		, ImageRadians radians_
		, RGBA8 color_
		, float colorplus_
		, XY scale_) {
		assert(typeId == cTypeId);
		z = z_;
		position = position_;
		anchor = anchor_;
		scale = scale_;
		if (fixedSize_.IsZeroSimple()) {
			fixedSize_ = { frame_.uvRect.w, frame_.uvRect.h };
		}
		size = fixedSize_;
		frame = std::move(frame_);
		keepAspect = keepAspect_;
		radians = std::numbers::pi_v<float> * 0.5f * (int32_t)radians_;
		color = color_;
		colorplus = colorplus_;

		RebuildScale();
		FillTrans();
		return *this;
	}

	Image& Image::SetFrame(Frame const& frame_) {
		frame = frame_;
		RebuildScale();
		return *this;
	}

	Image& Image::SetKeepAspect(bool keepAspect_) {
		keepAspect = keepAspect_;
		RebuildScale();
		return *this;
	}

	void Image::RebuildScale() {
		if (!frame.uvRect.w || !frame.uvRect.h) {
			fixedScale = 0;
			return;
		}
		fixedScale = { size.x / frame.uvRect.w, size.y / frame.uvRect.h };
		if (keepAspect) fixedScale = std::min(fixedScale.x, fixedScale.y);
	}

	void Image::ApplyLayout() {
		// A parent or a layouter may change size before the next transform pass, so the draw scale
		// has to be refit here instead of relying on every caller to call RebuildScale in time.
		RebuildScale();
	}

	void Image::Draw() {
		if (!frame.tex || !frame.uvRect.w || !frame.uvRect.h) return;
		auto const a = uint8_t(std::lround(std::clamp(float(color.a) * alpha, 0.f, 255.f)));
		// Draw around the center of the node box: aspect-fit content stays centered inside it and
		// radians rotates around the visual center instead of the top-left corner.
		GameBase::instance->Quad().Draw(*frame.tex, frame.uvRect
			, worldMinXY + worldSize * 0.5f, 0.5f
			, worldScale * fixedScale, radians, colorplus
			, { color.r, color.g, color.b, a });
	}

}
