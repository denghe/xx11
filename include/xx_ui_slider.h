#pragma once
#include "xx_ui_scale9.h"
#include "xx_ui_button.h"

namespace xx {

	struct Slider : InteractionNode {
		static constexpr uint32_t cTypeId{ 0x00002111 };

		bool callbackWhenBlockMoving{};	// user can set directly
		// Local margins for thumb travel. The whole node remains clickable.
		float insetLeft{}, insetRight{};
		double value{}, valueBak{};	// 0 ~ 1
		bool blockMoving{};

	private:
		float minFillWidth{};

	public:
		std::function<void(double)> onChanged = [](double v) { printf("Slider changed. v = %f\n", v); };
		// Style the parts on the first layout and on effective state transitions.
		void (*onStateChanged)(Slider&, UIState){};

		// Copy the selected defaults and state callback once, then commit.
		Slider& Init(int64_t z_, XY position_, XY anchor_, XY size_, double value_,
			SliderDefaults const& cfg = GameBase::instance->uiDefaults.slider);

		// Configure the three parts and add optional children before Commit.
		// Layout owns thumb.position.x and fill.size.x. Set fill.position.x independently.
		Slider& BeginInit(int64_t z_, XY position_, XY anchor_, XY size_, double value_);
		// Optional one-time copy, before applying local overrides.
		Slider& SetDefaults(SliderDefaults const& cfg);
		Slider& Commit();
		Slider& SetColorplus(float v);

		void ApplyLayout() override;

		Scale9& RefFill() { return At<Scale9>(0); }
		Scale9& RefThumb() { return At<Scale9>(1); }
		Scale9& RefBackground() { return At<Scale9>(2); }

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
