#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"

namespace xx {

	struct Link : Button {
		static constexpr uint32_t cTypeId{ 0x00061111 };

		float fontSize{ 32 };
		Weak<Node> hoverRoot;

		// Make Label; interaction states affect the text only.
		Link& Init(int64_t z_, XY position_, XY anchor_, float fontSize_ = 32);

		Label& RefText() { return At<Label>(0); }

		void ApplyLayout() override;
		int32_t OnMouseMove() override;
		int32_t Update() override;
		void Draw() override;

		// Set the label text, then refresh transforms and apply the skin.
		template<typename S>
		Link& SetTextFTR(S const& txt_ = {}) {
			RefText().SetText(txt_);
			FillTransRecursive();
			return *this;
		}
	};

}
