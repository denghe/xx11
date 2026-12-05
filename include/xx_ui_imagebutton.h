#pragma once
#include "xx_ui_button.h"

namespace xx {

	struct ImageButton : Button {
		static constexpr uint32_t cTypeId{ 0x00021111 };
		float borderWidth{};

		ImageButton& Init(int32_t z_, XY position_, XY anchor_, float borderWidth_
			, TinyFrame frame_
			, XY fixedSize_ = 0
			, bool keepAspect_ = true
		);

		void SkinUpdate() override;
	};

}
