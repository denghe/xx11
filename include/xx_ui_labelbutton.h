#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct LabelButton : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00011111 };

		// The label owns its position and font size. Only the total inset affects auto sizing.
		XY paddingSize{};
		bool autoWidth{}, autoHeight{}, autoFontSize{};
		void (*onStateChanged)(LabelButton&, UIState){};

		// Each zero dimension fits the text. Zero font size uses the supplied height minus padding.
		LabelButton& Init(int64_t z_, XY position_, XY anchor_, float fontSize_ = 0,
			XY fixedSize_ = {},
			LabelButtonDefaults const& cfg = GameBase::instance->uiDefaults.labelButton);
		LabelButton& Init(int64_t z_, XY position_, XY anchor_, XY size_,
			LabelButtonDefaults const& cfg = GameBase::instance->uiDefaults.labelButton) {
			return Init(z_, position_, anchor_, 0, size_, cfg);
		}
		LabelButton& BeginInit(int64_t z_, XY position_, XY anchor_, float fontSize_ = 0,
			XY fixedSize_ = {});
		LabelButton& BeginInit(int64_t z_, XY position_, XY anchor_, XY size_) {
			return BeginInit(z_, position_, anchor_, 0, size_);
		}
		LabelButton& SetDefaults(LabelButtonDefaults const& cfg);
		// Stage the text origin, auto sizing and any height-derived font size together.
		LabelButton& SetPaddings(Paddings const& paddings);
		LabelButton& Commit();
		LabelButton& SetColorplus(float v);
		void ApplyLayout() override;

		Label& RefText() { return At<Label>(0); }
		Scale9& RefBackground() { return At<Scale9>(1); }

		template<typename S>
		LabelButton& SetTextFTR(S const& txt_) {
			RefText().AssignText(txt_);
			return Commit();
		}
	};
}
