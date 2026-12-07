#pragma once
#include "xx_ui_imagebutton.h"
#include "xx_ui_label.h"

namespace xx {

	struct ImageLabelButton : Button {
		static constexpr uint32_t cTypeId{ 0x00051111 };

		XY fixedSize{};
		float fontSize{}, marginLeft{};
		bool autoMarginLeft{};

		// step 1
		ImageLabelButton& Init(int32_t z_, XY position_, XY anchor_
			, float fontSize_ = 0, float marginLeft_ = 0, XY fixedSize_ = {}
		);

		// step2: set icon( offset_'s pivot: 0.5 )
		ImageLabelButton& operator()(Frame frame_, XY fixedSize_, XY offset_, bool keepAspect_ = true);

		// step3: set text
		template<typename S>
		ImageLabelButton& operator()(S const& txt_) {
			auto& states = skin->imageLabelButton;
			auto& cfg = states.Get(enabled, selected || focused);
			XY pos{ marginLeft, cfg.paddings.bottom };
			auto& label = At<Label>(0);
			auto textSize = fontSize > 0 ? fontSize : fixedSize.y - cfg.paddings.TopBottom();
			label.Init(z + 1, pos, 0, textSize, RGBA8_White, cfg.colorplus, cfg.font)(txt_);
			skin->SkinUpdate(this);
			return *this;
		}

	};

}
