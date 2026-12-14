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
		XY fixedScale{};			// Drawn pixels per source pixel. Recomputed by RebuildScale.
		RGBA8 color{ RGBA8_White };	// Tint. Default stays visible when Init is not called.
		float radians{};
		float colorplus{ 1.f };
		bool keepAspect{ true };	// Stored so the fit policy survives later RebuildScale calls.

		Image& Init(int64_t z_, XY position_, XY anchor_
			, Frame frame_
			, XY fixedSize_ = 0
			, bool keepAspect_ = true
			, ImageRadians radians_ = ImageRadians::Zero
			, RGBA8 color_ = RGBA8_White
			, float colorplus_ = 1
			, XY scale_ = 1);

		// Swap the frame and refit the draw scale. Size is left untouched, so call
		// FillTrans / FillTransRecursive afterwards if the new frame should also resize the node.
		Image& SetFrame(Frame const& frame_);
		Image& SetKeepAspect(bool keepAspect_);

		// Fit the current frame to size using keepAspect. Only touches fixedScale: transforms are
		// refreshed by the next FillTrans, which reruns this through ApplyLayout.
		void RebuildScale();
		void ApplyLayout() override;
		void Draw() override;
	};

}
