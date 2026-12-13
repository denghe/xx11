#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_image.h"
#include "xx_ui_scale9.h"

namespace xx {

	struct CheckBox : Button {
		static constexpr uint32_t cTypeId{ 0x00041111 };
		bool value{};
		Frame icon0{}, icon1{};
		void (*onFocusChanged)(CheckBox&){};
		std::function<void(int32_t)> onValueChanged = [](bool v) { printf("CheckBox value = %d", v); };

		// Shorthand that follows the shared normal/highlight/dark defaults.
		CheckBox& Init(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_);

		// Configure the children directly. Layout only selects and fits the mark's frame.
		CheckBox& BeginInit(int64_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_);
		CheckBox& SetDefaults(CheckBoxDefaults const& cfg);
		CheckBox& Commit();

		void ApplyLayout() override;

		Label& RefText() { return At<Label>(0); }
		Image& RefCheckMark() { return At<Image>(1); }
		Scale9& RefBackground() { return At<Scale9>(2); }

		template<typename S>
		CheckBox& SetText(S const& txt_) {
			RefText().SetText(txt_);
			return *this;
		}

	private:
		bool followDefaults{}, wasFocused{};
	};

}
