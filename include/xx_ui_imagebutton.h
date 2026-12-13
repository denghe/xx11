#pragma once
#include "xx_ui_button.h"
#include "xx_ui_image.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct ImageButton : Button {
		static constexpr uint32_t cTypeId{ 0x00021111 };
		float borderWidth{};

		ImageButton& Init(int64_t z_, XY position_, XY anchor_, float borderWidth_
			, Frame frame_
			, XY fixedSize_ = 0
			, bool keepAspect_ = true
		);

		void ApplyLayout() override;

		Image& RefIcon() { return At<Image>(0); }
		Scale9& RefBackground() { return At<Scale9>(1); }
	};

}
