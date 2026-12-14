#pragma once
#include "xx_ui_button.h"
#include "xx_ui_image.h"

namespace xx {

	struct CheckBox : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x00041111 };

		bool value{};
		Frame icon0{}, icon1{};
		void (*onStateChanged)(CheckBox&, UIState){};
		std::function<void(bool)> onValueChanged;

		CheckBox& Init(int64_t z_, XY position_, XY anchor_, XY size_, bool value_,
			CheckBoxDefaults const& cfg = GameBase::instance->uiDefaults.checkBox);

		// Only the mark is built in. Position it and add optional children before Commit.
		CheckBox& BeginInit(int64_t z_, XY position_, XY anchor_, XY size_, bool value_);
		CheckBox& SetDefaults(CheckBoxDefaults const& cfg);
		CheckBox& Commit();
		CheckBox& SetColorplus(float v);
		Image& RefCheckMark() { return At<Image>(0); }

		// Stage a value silently, or refresh immediately and notify on change.
		CheckBox& SetValue(bool v);
		CheckBox& SetValueEx(bool v);
		void Click() override;
		void ApplyLayout() override;

	private:
		void RefreshCheckMark();
	};

}
