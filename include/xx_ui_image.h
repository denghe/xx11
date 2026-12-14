#pragma once
#include "xx_node.h"
#include "xx_frame.h"

namespace xx {

	enum class ImageRadians : int32_t {
		Zero = 0,		// 0 degrees
		PiDiv2 = 1,		// 90
		Pi = 2,			// 180
		NegPiDiv2 = -1,	// -90
		NegPi = -2		// -180
	};

	struct Image : Node {
		static constexpr uint32_t cTypeId{ 0x00000031 };

		Frame frame;
		XY fixedScale{};			// Local fit scale in source axes, before rotation and worldScale.
		RGBA8 color{ RGBA8_White };	// Tint. Default stays visible when Init is not called.
		float radians{};
		float colorplus{ 1.f };
		bool keepAspect{ true };	// Stored so the fit policy survives later RebuildScale calls.

		// fixedSize is the layout box after rotation. Zero uses the rotated frame size.
		// Omit scale to preserve the node's current scale.
		Image& Init(int64_t z_, XY position_, XY anchor_
			, Frame frame_
			, XY fixedSize_ = 0
			, bool keepAspect_ = true
			, ImageRadians radians_ = ImageRadians::Zero
			, RGBA8 color_ = RGBA8_White
			, float colorplus_ = 1) {
			return Init(z_, position_, anchor_, std::move(frame_), fixedSize_, keepAspect_
				, radians_, color_, colorplus_, scale);
		}
		Image& Init(int64_t z_, XY position_, XY anchor_, Frame frame_, XY fixedSize_
			, bool keepAspect_, ImageRadians radians_, RGBA8 color_, float colorplus_, XY scale_);

		XY GetNaturalSize() const;
		// SetFrame preserves the layout box. To resize, assign size = GetNaturalSize()
		// after swapping the frame, then call FillTrans (or FillTransRecursive for children).
		Image& SetFrame(Frame const& frame_);
		Image& SetKeepAspect(bool keepAspect_);

		// Refit without refreshing transforms. FillTrans also does this through ApplyLayout.
		void RebuildScale();
		// Legacy calls also set the policy for subsequent frame and layout changes.
		void RebuildScale(bool keepAspect_) { SetKeepAspect(keepAspect_); }
		void ApplyLayout() override;
		void Draw() override;
	};

}
