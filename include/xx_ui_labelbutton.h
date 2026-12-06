#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"

namespace xx {

	struct LabelButton : Button {
		static constexpr uint32_t cTypeId{ 0x00011111 };

		XY fixedSize{};
		float fontSize{};
		// Keep explicit text offsets when state paddings change.
		XY textPadding{};

		// step1
		LabelButton& Init(int32_t z_, XY position_, XY anchor_
			, float fontSize_ = 0, XY fixedSize_ = {}
		);

		// step2
		template<typename S>
		LabelButton& operator()(S const& txt_ = {}) {
			At<Label>(0)(txt_);
			GameBase::instance->defaultSkin->SkinUpdate(this);
			return *this;
		}
	};

}
