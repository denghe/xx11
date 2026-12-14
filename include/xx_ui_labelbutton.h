#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct LabelButton : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00011111 };

		void (*onStateChanged)(LabelButton&, UIState){};

		// Measure the initial caption before the first layout and hit registration.
		template<typename S>
		LabelButton& Init(int64_t z_, XY position_, XY anchor_, float fontSize_, S const& txt_,
			LabelButtonDefaults const& cfg = GameBase::instance->uiDefaults.labelButton) {
			return Init(z_, position_, anchor_, fontSize_, {}, txt_, cfg);
		}
		template<typename S>
		LabelButton& Init(int64_t z_, XY position_, XY anchor_, XY size_, S const& txt_,
			LabelButtonDefaults const& cfg = GameBase::instance->uiDefaults.labelButton) {
			return Init(z_, position_, anchor_, 0, size_, txt_, cfg);
		}

		// Each zero dimension fits the text. Zero font size uses the supplied height minus padding.
		template<typename S>
		LabelButton& Init(int64_t z_, XY position_, XY anchor_, float fontSize_, XY fixedSize_, S const& txt_,
			LabelButtonDefaults const& cfg = GameBase::instance->uiDefaults.labelButton) {
			return BeginInit(z_, position_, anchor_, fontSize_, fixedSize_).SetDefaults(cfg).SetTextFTR(txt_);
		}

		// For custom children or alignment, finish assembly before committing the caption.
		LabelButton& BeginInit(int64_t z_, XY position_, XY anchor_, float fontSize_,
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

	private:
		XY paddingSize{};
		bool autoWidth{}, autoHeight{}, autoFontSize{};
	};
}
