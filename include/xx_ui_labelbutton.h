#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct LabelButton : Button {
		static constexpr uint32_t cTypeId{ 0x00011111 };

		XY fixedSize{};
		float fontSize{};
		// Keep explicit text offsets when state paddings change.
		XY textPadding{};

		// Create the Label and Scale9 children.
		LabelButton& Init(int64_t z_, XY position_, XY anchor_
			, float fontSize_ = 0, XY fixedSize_ = {}
		);

		void ApplyLayout() override;

		Label& RefText() { return At<Label>(0); }
		Scale9& RefBackground() { return At<Scale9>(1); }

		// Set the label text, then refresh transforms and apply the skin.
		template<typename S>
		LabelButton& SetTextFTR(S const& txt_ = {}) {
			RefText().SetText(txt_);
			FillTransRecursive();
			return *this;
		}
	};

}
