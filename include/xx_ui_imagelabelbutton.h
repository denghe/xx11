#pragma once
#include "xx_ui_button.h"
#include "xx_ui_image.h"
#include "xx_ui_label.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct ImageLabelButton : Button {
		static constexpr uint32_t cTypeId{ 0x00051111 };

		XY fixedSize{};
		float fontSize{}, marginLeft{};
		bool autoMarginLeft{};

		// step 1
		ImageLabelButton& Init(int64_t z_, XY position_, XY anchor_
			, float fontSize_ = 0, float marginLeft_ = 0, XY fixedSize_ = {}
		);

		void ApplyLayout() override;

		Label& RefText() { return At<Label>(0); }
		Image& RefIcon() { return At<Image>(1); }
		Scale9& RefBackground() { return At<Scale9>(2); }

		// Step 2: set the icon; offset_ positions its center (anchor = 0.5).
		ImageLabelButton& SetIcon(Frame frame_, XY fixedSize_, XY offset_, bool keepAspect_ = true);

		// Step 3: Set the text.
		template<typename S>
		ImageLabelButton& SetText(S const& txt_) {
			auto& states = skin->imageLabelButton;
			auto& cfg = states.Get(this);
			XY pos{ marginLeft, cfg.paddings.bottom };
			auto& label = RefText();
			auto textSize = fontSize > 0 ? fontSize : fixedSize.y - cfg.paddings.TopBottom();
			label.Init(z + 1, pos, 0, textSize, RGBA8_White, cfg.colorplus, cfg.font).SetText(txt_);
			FillTransRecursive();
			return *this;
		}

	};

}
