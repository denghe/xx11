#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_scale9.h"
#include "xx_shader_quad.h"

namespace xx {

	// HSV color picker: a saturation / value square, a hue bar, an optional alpha
	// bar, a preview swatch and a hex label.
	// Colors are stored as RGBA8. Hue is kept while saturation or value is zero so
	// that dragging through gray or black does not lose the selected hue.
	struct ColorPicker : InteractionNode {
		static constexpr uint32_t cTypeId{ 0x00004111 };

		// Layout, in local units. Change before Init, or call FillTransRecursive afterwards.
		float barHeight{ 18.f };         // height of the hue and alpha bars
		float gap{ 8.f };                // space between the regions
		float previewWidth{ 84.f };      // right column width; 0 hides the preview
		float checkerSize{ 8.f };        // preview / alpha bar checker cell size
		float borderThickness{ 1.f };    // 0 disables the region borders
		float markerSize{ 12.f };        // saturation / value marker size
		float fontSize{ 16.f };          // initial size. Edit RefHexText().fontSize and Commit after BeginInit.
		bool alphaEnabled{ true };
		bool showHexText{ true };
		bool callbackWhenDragging{};     // true: onChanged also fires while dragging
		Paddings paddings{ 12, 12, 12, 12 };
		RGBA8 borderColor{ RGBA8_Black };
		RGBA8 markerColor{ RGBA8_White }, markerOutlineColor{ RGBA8_Black };
		RGBA8 checkerColor0{ RGBA8_White }, checkerColor1{ 204, 204, 204, 255 };
		void (*onStateChanged)(ColorPicker&, UIState){};

		// Current color and its HSV components, all in 0 ~ 1. alphaValue is the color
		// alpha; Node::alpha stays the control's opacity.
		// Read them directly; change them through SetColor / SetHSV.
		RGBA8 color{ RGBA8_White };
		double hue{}, saturation{}, value{}, alphaValue{ 1 };

		std::function<void(RGBA8)> onChanged = [](RGBA8 c) {
			printf("ColorPicker changed. color = %d, %d, %d, %d\n", c.r, c.g, c.b, c.a);
		};
		// Assign before Init, or call FillTransRecursive afterwards: the hex label caches its text.
		std::function<std::string(RGBA8)> colorToString = [](RGBA8 c) { return ToHex(c, false); };

		static RGBA8 FromHSV(double h_, double s_, double v_, double a_ = 1);
		static void ToHSV(RGBA8 c_, double& h_, double& s_, double& v_);
		static std::string ToHex(RGBA8 c_, bool withAlpha_ = false);

		ColorPicker& Init(int64_t z_, XY position_, XY anchor_, XY size_
			, RGBA8 color_ = RGBA8_White, bool alphaEnabled_ = true
			, ColorPickerDefaults const& defaults_ = GameBase::instance->uiDefaults.colorPicker);
		ColorPicker& BeginInit(int64_t z_, XY position_, XY anchor_, XY size_
			, RGBA8 color_ = RGBA8_White, bool alphaEnabled_ = true);
		ColorPicker& SetDefaults(ColorPickerDefaults const& cfg);
		ColorPicker& Commit();
		ColorPicker& SetColorplus(float v);

		// Silent setters only update the fields; the Ex forms also refresh and notify.
		ColorPicker& SetColor(RGBA8 color_);
		ColorPicker& SetColorEx(RGBA8 color_);
		// A negative alpha keeps the current one.
		ColorPicker& SetHSV(double h_, double s_, double v_, double a_ = -1);
		ColorPicker& SetHSVEx(double h_, double s_, double v_, double a_ = -1);

		RGBA8 GetColor() const { return color; }
		std::string GetColorText() const { return colorToString(color); }

		Label& RefHexText() { return At<Label>(0); }
		Scale9& RefBackground() { return background; }

		void SetFocus() override;
		bool CanYieldFocus() const override { return dragging == Parts::None && InteractionNode::CanYieldFocus(); }
		virtual int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnMouseMove() override;
		int32_t Update() override;
		void ApplyLayout() override;
		void TransUpdate() override;
		void Draw() override;

	private:
		enum class Parts : int32_t { None, SV, Hue, Alpha };

		Parts dragging{ Parts::None };
		RGBA8 colorBak{ RGBA8_White };
		// Local-space rectangles: bottom-left position and size.
		XY svPos{}, svSize{}, huePos{}, hueSize{}, alphaPos{}, alphaSize{}
			, previewPos{}, previewSize{}, textPos{};
		// Draw inline so the background stays behind this control's custom content.
		Scale9 background;
		std::string labelText;
		bool layoutValid{};

		Parts HitTest(XY localPos_) const;
		void Layout();
		void SyncColor();
		void MousePos2Value();
		void DragEnd();
	};

}
