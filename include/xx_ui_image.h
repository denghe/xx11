#pragma once
#include "xx_node.h"
#include "xx_frame.h"

namespace xx {

	enum class ImageRadians : int32_t {
		Zero = 0,		// 0'
		PiDiv2 = 1,		// 90'
		Pi = 2,			// 180'
		NegPiDiv2 = -1,	// -90'
		NegPi = -2		// -180'
	};

	struct Image : Node {
		static constexpr uint32_t cTypeId{ 0x00000031 };

		Frame frame;
		XY fixedScale{};
		RGBA8 color{};
		float radians{};
		float colorplus{ 1.f };

		Image& Init(int64_t z_, XY position_, XY anchor_
			, Frame frame_
			, XY fixedSize_ = 0
			, bool keepAspect_ = true
			, ImageRadians radians_ = ImageRadians::Zero
			, RGBA8 color_ = RGBA8_White
			, float colorplus_ = 1);

		// Refit the current frame to size without resetting other node properties.
		void RebuildScale(bool keepAspect_ = true);
		void Draw() override;
	};

}
