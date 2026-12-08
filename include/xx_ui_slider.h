#pragma once
#include "xx_ui_label.h"
#include "xx_ui_scale9.h"
#include "xx_ui_button.h"

namespace xx {

	struct Slider : InteractionNode {
		static constexpr uint32_t cTypeId{ 0x00002111 };

		bool callbackWhenBlockMoving{};	// user can set directly
		float height{}, widthTxtLeft{}, widthBar{}, widthTxtRight{};
		double value{}, valueBak{};	// 0 ~ 1
		bool blockMoving{};

		std::function<void(double)> onChanged = [](double v) { printf("Slider changed. v = %f\n", v); };
		std::function<std::string(double)> valueToString = [](double v)->std::string {
			return std::to_string(int32_t(v * 100));
		};

		Slider& Init(int32_t z_, XY position_, XY anchor_
			, float height_
			, float widthTxtLeft_, float widthBar_, float widthTxtRight_
			, double value_
		);

		Label& RefLeftLabel() { return At<Label>(0); }
		Label& RefRightLabel() { return At<Label>(3); }
		Scale9& RefBar() { return At<Scale9>(1); }
		Scale9& RefBlock() { return At<Scale9>(2); }
		Scale9& RefBackground() { return At<Scale9>(4); }

		template<typename S>
		Slider& operator()(S const& txtLeft_) {
			RefLeftLabel().SetText(txtLeft_);
			return *this;
		}

		Slider& SetValue(double v);

        // SetValue + FillTransRecursive + onChanged
		Slider& SetValueEx(double v);

		void DragEnd();
        void MousePos2Value();
		virtual int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnMouseMove() override;
		int32_t Update() override;

	};
}
