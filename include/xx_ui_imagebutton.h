#pragma once
#include "xx_ui_button.h"
#include "xx_ui_image.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct ImageButton : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00021111 };
		void (*onStateChanged)(ImageButton&, UIState){};

		ImageButton& Init(int64_t z_, XY position_, XY anchor_, float borderWidth_
			, Frame frame_
			, XY fixedSize_ = 0
			, bool keepAspect_ = true
			, ImageButtonDefaults const& cfg = GameBase::instance->uiDefaults.imageButton);
		ImageButton& BeginInit(int64_t z_, XY position_, XY anchor_, float borderWidth_,
			Frame frame_, XY fixedSize_ = 0, bool keepAspect_ = true);
		ImageButton& SetDefaults(ImageButtonDefaults const& cfg);
		ImageButton& Commit();
		ImageButton& SetColorplus(float v);

		void ApplyLayout() override;

		Image& RefIcon() { return At<Image>(0); }
		Scale9& RefBackground() { return At<Scale9>(1); }
	};

}
