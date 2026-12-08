#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"

namespace xx {

	struct CheckBox : Button {
		static constexpr uint32_t cTypeId{ 0x00041111 };
		bool value{};
		std::function<void(int32_t)> onValueChanged = [](bool v) { printf("CheckBox value = %d", v); };

		CheckBox& Init(int32_t z_, XY position_, XY anchor_, XY fixedSize_, bool value_);

		template<typename S>
		CheckBox& operator()(S const& txt_) {
			At<Label>(0).SetText(txt_);
			return *this;
		}

	};

}
