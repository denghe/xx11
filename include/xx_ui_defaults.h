#pragma once
#include "xx_ui_utils.h"
#include "xx_bmfont.h"

namespace xx {

	struct Window;
	struct TaskBar;
	struct Button;
	struct LabelButton;
	struct ImageButton;
	struct ImageLabelButton;
	struct Link;
	struct CheckBox;
	struct Slider;
	struct ColorPicker;
	struct TextInput;
	struct DropDownList;
	struct DropDownListItem;
	struct DropDownList2;
	struct DropDownList2Item;
	struct ScrollView;
	struct ScrollBarBase;
	struct LogView;

	struct ButtonDefaults {
		void (*onStateChanged)(Button&, UIState){};
	};

	struct TaskBarStyle {
		RGBA8 backgroundColor{ 28, 32, 40, 248 };
		RGBA8 borderColor{ 65, 72, 84, 255 };
		RGBA8 hoverColor{ 255, 255, 255, 20 };
		RGBA8 activeColor{ 255, 255, 255, 30 };
		RGBA8 accentColor{ 96, 180, 255, 255 };
		RGBA8 inactiveIndicatorColor{ 145, 151, 162, 255 };
		RGBA8 iconColor{ 205, 222, 242, 255 };
		// height is the bar thickness: height on Top/Bottom, width on Left/Right.
		float height{ 48.f }, buttonSize{ 40.f }, spacing{ 4.f }, padding{ 8.f }, iconSize{ 24.f };
	};

	struct TaskBarDefaults : TaskBarStyle {
		void (*onStateChanged)(TaskBar&, UIState){};
	};

	// Drawing inputs only. Each control owns its layout and appearance values.
	struct S9Cfg {
		Frame frame{};
		XY textureScale{};
		UVRect center{};
		RGBA8 color{ RGBA8_White };
		// Optional outer border; an empty frame disables it.
		Frame borderFrame{};
		RGBA8 borderColor{ RGBA8_White };
		// Border thickness ratio (0 ~ n): 1 keeps the source thickness, 0 hides the ring.
		float borderThickness{ 1.f };
	};

	struct WindowChrome {
		// Layout in local units, independent of the image's nine-slice cuts.
		// Top content padding starts below the title bar. Order: top, right, bottom, left.
		Paddings contentPaddings{ 0, 2, 2, 2 };
		Paddings titlePaddings{ 2, 2, 0, 14 };
		float titleHeight{ 44.f }, buttonWidth{ 44.f };
		RGBA8 textColor{ RGBA8_White };
		RGBA8 buttonHoverColor{ 68, 99, 130, 255 };
		RGBA8 closeHoverColor{ 195, 57, 67, 255 };
		RGBA8 modalShadeColor{ 0, 0, 0, 150 };
		// Optional button glyphs. Missing frames keep the built-in drawing for that state.
		// restoreFrame is used when either the minimize or maximize button restores the window.
		Frame minimizeFrame{}, maximizeFrame{}, restoreFrame{}, closeFrame{};
	};

	struct WindowDefaults : WindowChrome {
		void (*onStateChanged)(Window&, UIState){};
		Shared<BMFont> font{};
		// One nine-slice image supplies the frame, title bar and content background.
		S9Cfg background{};
		float colorplus{ 1.f };
		float fontSize{ 24.f };
	};

	struct LabelButtonDefaults {
		S9Cfg background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		float colorplus{ 1.f };
		void (*onStateChanged)(LabelButton&, UIState){};
	};

	struct LinkDefaults {
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		float colorplus{ 1.f };
		// Local units; zero thickness disables the underline for this state.
		float underlineThickness{};
		// Gap from the bottom of the glyphs to the top of the underline.
		float underlineOffset{ 2.f };
		void (*onStateChanged)(Link&, UIState){};
	};

	struct ImageButtonDefaults {
		S9Cfg background{};
		float colorplus{ 1.f };
		void (*onStateChanged)(ImageButton&, UIState){};
	};

	struct ImageLabelButtonDefaults {
		S9Cfg background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		float colorplus{ 1.f };
		void (*onStateChanged)(ImageLabelButton&, UIState){};
	};

	struct CheckBoxDefaults {
		S9Cfg background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		Frame icon0{}, icon1{};
		float colorplus{ 1.f };
		void (*onStateChanged)(CheckBox&, UIState){};
	};

	struct DropDownListDefaults {
		S9Cfg background{}, popup{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		Frame icon{};
		float colorplus{ 1.f };
		void (*onStateChanged)(DropDownList&, UIState){};
		void (*onStateChanged2)(DropDownList2&, UIState){};
	};

	struct DropDownListItemDefaults {
		Paddings paddings{};
		Shared<BMFont> font{};
		Frame icon{};
		RGBA8 textColor{};
		RGBA8 markerColor{}, selectedMarkerColor{};
		float colorplus{ 1.f };
		void (*onStateChanged)(DropDownListItem&, UIState){};
		void (*onStateChanged2)(DropDownList2Item&, UIState){};
	};

	struct SliderDefaults {
		S9Cfg background{}, bar{}, block{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		float colorplus{ 1.f };
		void (*onStateChanged)(Slider&, UIState){};
	};

	struct ColorPickerDefaults {
		S9Cfg background{};
		Paddings paddings{ 12, 12, 12, 12 };
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White };
		RGBA8 borderColor{ RGBA8_Black };
		RGBA8 markerColor{ RGBA8_White }, markerOutlineColor{ RGBA8_Black };
		RGBA8 checkerColor0{ 255, 255, 255, 255 }, checkerColor1{ 204, 204, 204, 255 };
		float colorplus{ 1.f };
		void (*onStateChanged)(ColorPicker&, UIState){};
	};

	struct TextInputDefaults {
		S9Cfg background{};
		Paddings paddings{};
		Shared<BMFont> font{};
		RGBA8 textColor{ RGBA8_White }, placeholderColor{ 160, 160, 160, 255 };
		RGBA8 caretColor{ RGBA8_White }, selectionColor{ 45, 100, 180, 180 };
		float colorplus{ 1.f };
		void (*onStateChanged)(TextInput&, UIState){};
	};

	struct ScrollBarDefaults {
		// Vertical width / horizontal height, in local units.
		float scrollBarWidth{}, scrollBarHeight{};
		// Horizontal / vertical opacity, multiplied by the view's alpha.
		float scrollBarHorizontalAlpha{}, scrollBarVerticalAlpha{};
		// Each bar selects its own normal, highlight or dark appearance.
		S9Cfg scrollBarTrack{}, scrollBarThumb{};
		float scrollBarColorplus{ 1.f };
		void (*onBarStateChanged)(ScrollBarBase&, UIState){};
	};

	struct ScrollViewDefaults : ScrollBarDefaults {
		S9Cfg background{};
		Paddings backgroundPaddings{};
		float colorplus{ 1.f };
		void (*onStateChanged)(ScrollView&, UIState){};
		void (*onLogStateChanged)(LogView&, UIState){};
	};

	struct UIDefaults {
		ButtonDefaults button{};
		Shared<BMFont> font{};
		LabelButtonDefaults labelButton{};
		WindowDefaults window{};
		TaskBarDefaults taskBar{};
		LinkDefaults link{};
		ImageButtonDefaults imageButton{};
		ImageLabelButtonDefaults imageLabelButton{};
		CheckBoxDefaults checkBox{};
		DropDownListDefaults dropDownList{};
		DropDownListItemDefaults dropDownListItem{};
		SliderDefaults slider{};
		ColorPickerDefaults colorPicker{};
		TextInputDefaults textInput{};
		ScrollViewDefaults scrollView{};

		// Compile the brightness values into captureless callbacks for each control.
		template<float normalColorplus, float highlightColorplus, float darkColorplus>
		void FillSettings(Shared<BMFont> const& font, RGBA8 fontColor, S9Cfg const& background,
			Paddings const& paddings,
			S9Cfg const& panel, S9Cfg const& bar, S9Cfg const& block, Frame const& checkbox0,
			Frame const& checkbox1, Frame const& dropdownIcon, Frame const& dropdownHead,
			RGBA8 linkTextColor = { 100, 180, 255, 255 }, float linkUnderlineThickness = 1.f,
			RGBA8 dropdownItemMarkerColor = RGBA8_White, RGBA8 dropdownItemSelectedMarkerColor = RGBA8_Green,
			Paddings const& colorPickerPaddings = { 14, 14, 14, 14 },
			Paddings const& scrollViewPaddings = { 4, 4, 4, 4 },
			float scrollBarWidth = 16.f, float scrollBarHeight = 16.f,
			float scrollBarHorizontalAlpha = 1.f, float scrollBarVerticalAlpha = 1.f,
			float scrollBarColorplus = 0.4f) {
			this->font = font;

			auto applyBrightness = [](auto& control, UIState state) {
				control.SetColorplus(state == UIState::Disabled ? darkColorplus
					: state == UIState::Highlight ? highlightColorplus : normalColorplus);
			};
			auto init = [&](auto& cfg) {
				if constexpr (requires { cfg.font; }) cfg.font = font;
				if constexpr (requires { cfg.textColor; }) cfg.textColor = fontColor;
				if constexpr (requires { cfg.background; }) cfg.background = background;
				if constexpr (requires { cfg.paddings; }) cfg.paddings = paddings;
				cfg.colorplus = normalColorplus;
				cfg.onStateChanged = applyBrightness;
			};
			init(labelButton);
			init(link);
			init(imageButton);
			init(imageLabelButton);
			init(checkBox);
			init(dropDownList);
			init(dropDownListItem);
			init(slider);
			init(colorPicker);
			init(textInput);
			init(scrollView);

			dropDownList.onStateChanged2 = applyBrightness;
			dropDownListItem.onStateChanged2 = applyBrightness;
			scrollView.onBarStateChanged = applyBrightness;
			scrollView.onLogStateChanged = applyBrightness;

			// per control parts
			window.font = font;
			window.background = panel;
			window.colorplus = normalColorplus;
			window.textColor = fontColor;

			link.textColor = linkTextColor;
			link.underlineThickness = linkUnderlineThickness;

			checkBox.icon0 = checkbox0;
			checkBox.icon1 = checkbox1;

			dropDownList.popup = panel;
			dropDownList.icon = dropdownIcon;

			dropDownListItem.icon = dropdownHead;
			dropDownListItem.markerColor = dropdownItemMarkerColor;
			dropDownListItem.selectedMarkerColor = dropdownItemSelectedMarkerColor;

			slider.bar = bar;
			slider.block = block;

			colorPicker.background = panel;
			colorPicker.paddings = colorPickerPaddings;

			auto& sv = scrollView;
			sv.background = panel;
			sv.backgroundPaddings = scrollViewPaddings;
			sv.scrollBarWidth = scrollBarWidth;
			sv.scrollBarHeight = scrollBarHeight;
			sv.scrollBarHorizontalAlpha = scrollBarHorizontalAlpha;
			sv.scrollBarVerticalAlpha = scrollBarVerticalAlpha;
			sv.scrollBarTrack = bar;
			sv.scrollBarThumb = block;
			sv.scrollBarColorplus = scrollBarColorplus;
		}
	};
}
