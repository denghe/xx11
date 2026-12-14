#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"

namespace xx {

	struct Link : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00061111 };

		float underlineThickness{}, underlineOffset{};
		void (*onStateChanged)(Link&, UIState){};
		Weak<Node> hoverRoot;

		// Measure the initial text before the first layout and hit registration.
		template<typename S>
		Link& Init(int64_t z_, XY position_, XY anchor_, float fontSize_, S const& txt_,
			LinkDefaults const& cfg = GameBase::instance->uiDefaults.link) {
			return BeginInit(z_, position_, anchor_, fontSize_).SetDefaults(cfg).SetTextFTR(txt_);
		}

		Link& BeginInit(int64_t z_, XY position_, XY anchor_, float fontSize_ = 32);
		Link& SetDefaults(LinkDefaults const& cfg);
		Link& Commit();
		Link& SetColorplus(float v);

		Label& RefText() { return At<Label>(0); }

		void ApplyLayout() override;
		int32_t OnMouseMove() override;
		int32_t Update() override;
		void Draw() override;

		// Set the label text, then refresh transforms.
		template<typename S>
		Link& SetTextFTR(S const& txt_ = {}) {
			RefText().AssignText(txt_);
			return Commit();
		}
	};

}
