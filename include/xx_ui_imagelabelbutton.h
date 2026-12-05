#pragma once
#include "xx_ui_imagebutton.h"
#include "xx_ui_label.h"

namespace xx {

	struct ImageLabelButton : Button {
		static constexpr uint32_t cTypeId{ 0x00051111 };

		XY fixedSize{};
		float fontSize{}, marginLeft{};

		// step 1
		ImageLabelButton& Init(int32_t z_, XY position_, XY anchor_
			, float fontSize_ = 0, float marginLeft_ = 0, XY fixedSize_ = {}
		);

		// step2: set icon( offset_'s pivot: 0.5 )
		ImageLabelButton& operator()(Frame frame_, XY fixedSize_, XY offset_, bool keepAspect_ = true);

		// step3: set text
		template<typename S>
		ImageLabelButton& operator()(S const& txt_) {
			auto& skin = *GameBase::instance->defaultSkin;
			auto& cfg = selected || focused ? skin.cfg_s9_button_highlight : skin.cfg_s9_button_normal;
			XY pos{ marginLeft, cfg.paddings.bottom };
			At<Label>(0).Init(z + 1, pos, 0, fontSize)(txt_);
			GameBase::instance->defaultSkin->SkinUpdate(this);
			return *this;
		}

	};

}
