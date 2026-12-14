#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_image.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct CheckBox : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00041111 };

		bool value{};
		Frame icon0{}, icon1{};
		// Style the parts on the first layout and on effective state transitions.
		void (*onStateChanged)(CheckBox&, UIState){};
		std::function<void(int32_t)> onValueChanged = [](bool v) { printf("CheckBox value = %d", v); };

		// Make the caption and its glyphs available to the first state callback.
		template<typename S>
		CheckBox& Init(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_, S const& txt_,
			CheckBoxDefaults const& cfg = GameBase::instance->uiDefaults.checkBox) {
			BeginInit(z_, position_, anchor_, fixedSize_, value_).SetDefaults(cfg);
			RefText().AssignText(txt_);
			return Commit();
		}

		// Configure the children directly. Layout only selects and fits the mark's frame.
		CheckBox& BeginInit(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_);
		CheckBox& SetDefaults(CheckBoxDefaults const& cfg);
		CheckBox& Commit();
		CheckBox& SetColorplus(float v);

		void ApplyLayout() override;

		Label& RefText() { return At<Label>(0); }
		Image& RefCheckMark() { return At<Image>(1); }
		Scale9& RefBackground() { return At<Scale9>(2); }

		template<typename S>
		CheckBox& SetText(S const& txt_) {
			RefText().SetText(txt_);
			return *this;
		}
	};

}
