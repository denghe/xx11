#pragma once
#include "xx_ui_button.h"
#include "xx_ui_image.h"
#include "xx_ui_label.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct ImageLabelButton : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00051111 };

		Paddings paddings{};
		bool autoWidth{}, autoHeight{}, autoFontSize{}, autoMarginLeft{};
		void (*onStateChanged)(ImageLabelButton&, UIState){};

		ImageLabelButton& Init(int64_t z_, XY position_, XY anchor_, float fontSize_ = 0,
			float marginLeft_ = 0, XY fixedSize_ = {},
			ImageLabelButtonDefaults const& cfg = GameBase::instance->uiDefaults.imageLabelButton);
		ImageLabelButton& BeginInit(int64_t z_, XY position_, XY anchor_, float fontSize_ = 0,
			float marginLeft_ = 0, XY fixedSize_ = {});
		ImageLabelButton& SetDefaults(ImageLabelButtonDefaults const& cfg);
		ImageLabelButton& Commit();
		ImageLabelButton& SetColorplus(float v);
		void ApplyLayout() override;

		Label& RefText() { return At<Label>(0); }
		Image& RefIcon() { return At<Image>(1); }
		Scale9& RefBackground() { return At<Scale9>(2); }

		// Step 2: set the icon; offset_ positions its center (anchor = 0.5).
		ImageLabelButton& SetIcon(Frame frame_, XY fixedSize_, XY offset_, bool keepAspect_ = true);

		template<typename S>
		ImageLabelButton& SetText(S const& txt_) {
			RefText().AssignText(txt_);
			return Commit();
		}
	};
}
