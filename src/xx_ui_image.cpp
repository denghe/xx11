#include "xx_ui_image.h"
#include "xx_gamebase.h"

namespace xx {

	static constexpr float imageQuarterTurn = std::numbers::pi_v<float> * 0.5f;

	// A quarter turn exchanges the axes of sizes and scale factors in either direction.
	static XY ImageAxes(XY value, float radians) {
		return std::abs(radians) == imageQuarterTurn ? XY{ value.y, value.x } : value;
	}

	Image& Image::Init(int64_t z_, XY position_, XY anchor_
		, Frame frame_
		, XY fixedSize_
		, bool keepAspect_
		, ImageRadians radians_
		, RGBA8 color_
		, float colorplus_
		, XY scale_) {
		frame = std::move(frame_);
		keepAspect = keepAspect_;
		radians = imageQuarterTurn * static_cast<int32_t>(radians_);
		color = color_;
		colorplus = colorplus_;
		if (fixedSize_.IsZeroSimple()) fixedSize_ = GetNaturalSize();
		return InitDerived<Image>(z_, position_, anchor_, scale_, fixedSize_);
	}

	XY Image::GetNaturalSize() const {
		return ImageAxes(frame.Size(), radians);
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
		fixedScale = ImageAxes(size, radians) / frame.Size();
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
		// Quad scales before rotating, so express non-uniform world scale in source axes.
		GameBase::instance->Quad().Draw(*frame.tex, frame.uvRect
			, worldMinXY + worldSize * 0.5f, 0.5f
			, ImageAxes(worldScale, radians) * fixedScale, radians, colorplus
			, { color.r, color.g, color.b, a });
	}

}
