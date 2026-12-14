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

	private:
		float minFillWidth{};
		double displayedValue{ -1 };

	public:
		std::function<void(double)> onChanged = [](double v) { printf("Slider changed. v = %f\n", v); };
		std::function<std::string(double)> valueToString = [](double v)->std::string {
			return std::to_string(int32_t(v * 100));
		};
		// Style the parts on the first layout and on effective state transitions.
		void (*onStateChanged)(Slider&, UIState){};

		// Copy the selected defaults and state callback once, then commit.
		Slider& Init(int64_t z_, XY position_, XY anchor_, float height_,
			float widthTxtLeft_, float widthBar_, float widthTxtRight_, double value_,
			SliderDefaults const& cfg = GameBase::instance->uiDefaults.slider);

		// Configure the five children directly between BeginInit and Commit.
		// The fill grows from its left edge to the thumb. Layout owns fill.size.x,
		// thumb.position.x and the formatted value, leaving the other inputs alone.
		Slider& BeginInit(int64_t z_, XY position_, XY anchor_, float height_,
			float widthTxtLeft_, float widthBar_, float widthTxtRight_, double value_);
		// Optional one-time copy, before applying local overrides.
		Slider& SetDefaults(SliderDefaults const& cfg);
		// Commit again after changing the formatter or editing label fields directly.
		Slider& Commit();
		Slider& SetColorplus(float v);

		void ApplyLayout() override;

		Label& RefCaption() { return At<Label>(0); }
		Label& RefValueText() { return At<Label>(3); }
		Scale9& RefFill() { return At<Scale9>(1); }
		Scale9& RefThumb() { return At<Scale9>(2); }
		Scale9& RefBackground() { return At<Scale9>(4); }

		template<typename S>
		Slider& operator()(S const& txtLeft_) {
			RefCaption().SetText(txtLeft_);
			return *this;
		}

		Slider& SetValue(double v);

        // SetValue + FillTransRecursive + onChanged
		Slider& SetValueEx(double v);

		void DragEnd();
        void MousePos2Value();
		void SetFocus() override;
		bool CanYieldFocus() const override { return !blockMoving && InteractionNode::CanYieldFocus(); }
		virtual int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnMouseMove() override;
		int32_t Update() override;
	};
}
