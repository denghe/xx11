#include "xx_ui_skin.h"
#include "xx_gamebase.h"
#include "xx_ui_labelbutton.h"
#include "xx_ui_link.h"
#include "xx_ui_imagebutton.h"
#include "xx_ui_imagelabelbutton.h"
#include "xx_ui_checkbox.h"
#include "xx_ui_dropdownlist.h"
#include "xx_ui_dropdownlist2.h"
#include "xx_ui_slider.h"
#include "xx_ui_colorpicker.h"
#include "xx_ui_textinput.h"
#include "xx_ui_scrollview.h"
#include "xx_ui_image.h"
#include "xx_ui_window.h"
#include "xx_ui_taskbar.h"

namespace xx {

	void Skin::FillSettings(Shared<BMFont> const& font, RGBA8 fontColor, S9Cfg const& background,
		Paddings const& paddings, float normalColorplus, float highlightColorplus, float darkColorplus,
		S9Cfg const& panel, S9Cfg const& bar, S9Cfg const& block, Frame const& checkbox0,
		Frame const& checkbox1, Frame const& dropdownIcon, Frame const& dropdownHead,
		RGBA8 linkTextColor, float linkUnderlineThickness,
		RGBA8 dropdownItemMarkerColor, RGBA8 dropdownItemSelectedMarkerColor,
		Paddings const& colorPickerPaddings, Paddings const& scrollViewPaddings,
		float scrollBarWidth, float scrollBarHeight,
		float scrollBarHorizontalAlpha, float scrollBarVerticalAlpha, float scrollBarColorplus) {

		this->font = font;

		auto init = [&](auto& states) {
			auto& normal = states.normal;
			if constexpr (requires { normal.font; }) normal.font = font;
			if constexpr (requires { normal.textColor; }) normal.textColor = fontColor;
			if constexpr (requires { normal.background; }) normal.background = background;
			if constexpr (requires { normal.paddings; }) normal.paddings = paddings;
			normal.colorplus = normalColorplus;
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

		// per control parts
		window.background = panel;
		window.colorplus = normalColorplus;
		window.textColor = fontColor;

		link.normal.textColor = linkTextColor;
		link.normal.underlineThickness = linkUnderlineThickness;

		checkBox.normal.icon0 = checkbox0;
		checkBox.normal.icon1 = checkbox1;

		dropDownList.normal.popup = panel;
		dropDownList.normal.icon = dropdownIcon;

		dropDownListItem.normal.icon = dropdownHead;
		dropDownListItem.normal.markerColor = dropdownItemMarkerColor;
		dropDownListItem.normal.selectedMarkerColor = dropdownItemSelectedMarkerColor;

		slider.normal.bar = bar;
		slider.normal.block = block;

		colorPicker.normal.background = panel;
		colorPicker.normal.paddings = colorPickerPaddings;

		auto& sv = scrollView.normal;
		sv.background = panel;
		sv.backgroundPaddings = scrollViewPaddings;
		sv.scrollBarWidth = scrollBarWidth;
		sv.scrollBarHeight = scrollBarHeight;
		sv.scrollBarHorizontalAlpha = scrollBarHorizontalAlpha;
		sv.scrollBarVerticalAlpha = scrollBarVerticalAlpha;
		sv.scrollBarTrack = bar;
		sv.scrollBarThumb = block;
		sv.scrollBarColorplus = scrollBarColorplus;

		// highlight / dark copy normal, only colorplus differs
		auto propagate = [&](auto& states) {
			states.highlight = states.dark = states.normal;
			states.highlight.colorplus = highlightColorplus;
			states.dark.colorplus = darkColorplus;
		};
		propagate(labelButton);
		propagate(link);
		propagate(imageButton);
		propagate(imageLabelButton);
		propagate(checkBox);
		propagate(dropDownList);
		propagate(dropDownListItem);
		propagate(slider);
		propagate(colorPicker);
		propagate(textInput);
		propagate(scrollView);

		// The bar reads its own per-state value, so scale it with each state's colorplus.
		scrollView.normal.scrollBarColorplus = scrollBarColorplus * normalColorplus;
		scrollView.highlight.scrollBarColorplus = scrollBarColorplus * highlightColorplus;
		scrollView.dark.scrollBarColorplus = scrollBarColorplus * darkColorplus;
	}

	std::pair<bool, bool> detail::GetInteractionSkinState(Node const* node) {
		if (node->IsBaseOf<DropDownList2Item>()) {
			auto item = static_cast<DropDownList2Item const*>(node);
			return { item->enabled && item->owner && item->owner->enabled, item->highLight };
		}
		if (node->IsBaseOf<DropDownListItem>()) {
			auto item = static_cast<DropDownListItem const*>(node);
			return { item->enabled && item->owner->enabled, item->highLight };
		}
		if (node->IsBaseOf<ScrollView::ScrollBar>()) {
			auto view = node->parent.TryGetPointer();
			return { node->enabled && (!view || view->enabled), node->focused };
		}
		return { node->enabled, node->selected || node->focused || node->hovered };
	}

	void Skin::OnFocus(InteractionNode* node) {
		auto g = GameBase::instance;
		g->PlayAudio(g->embed.ss_ui_focus);
	}

	void Skin::SkinUpdate(Node* node) {
		if (node->IsBaseOf<TaskBar>()) {
			static_cast<TaskBar*>(node)->ApplyLayout();
			return;
		}
		if (node->IsBaseOf<Window>()) {
			static_cast<Window*>(node)->ApplyLayout();
			return;
		}
		// Concrete overloads skip controls whose children are not initialized yet.
		if (node->IsBaseOf<LabelButton>()) {
			SkinUpdate(static_cast<LabelButton*>(node));
		}
		else if (node->IsBaseOf<Link>()) {
			SkinUpdate(static_cast<Link*>(node));
		}
		else if (node->IsBaseOf<Slider>()) {
			SkinUpdate(static_cast<Slider*>(node));
		}
		else if (node->IsBaseOf<TextInput>()) {
			SkinUpdate(static_cast<TextInput*>(node));
		}
		else if (node->IsBaseOf<ColorPicker>()) {
			SkinUpdate(static_cast<ColorPicker*>(node));
		}
		else if (node->IsBaseOf<CheckBox>()) {
			SkinUpdate(static_cast<CheckBox*>(node));
		}
		else if (node->IsBaseOf<ImageButton>()) {
			SkinUpdate(static_cast<ImageButton*>(node));
		}
		else if (node->IsBaseOf<ImageLabelButton>()) {
			SkinUpdate(static_cast<ImageLabelButton*>(node));
		}
		else if (node->IsBaseOf<DropDownList>()) {
			SkinUpdate(static_cast<DropDownList*>(node));
		}
		else if (node->IsBaseOf<DropDownListItem>()) {
			SkinUpdate(static_cast<DropDownListItem*>(node));
		}
		else if (node->IsBaseOf<DropDownList2>()) {
			SkinUpdate(static_cast<DropDownList2*>(node));
		}
		else if (node->IsBaseOf<DropDownList2Item>()) {
			SkinUpdate(static_cast<DropDownList2Item*>(node));
		}
	}

	void Skin::SkinUpdate(LabelButton* node) {
		if (node->children.len < 2) return;
		assert(node->children.len == 2);
		auto& cfg = labelButton.Get(node);
		auto& background = cfg.background;
		auto& label = node->RefText();
		auto textSize = node->fontSize > 0 ? node->fontSize : node->fixedSize.y - cfg.paddings.TopBottom();
		auto textPosition = label.position - node->textPadding + cfg.paddings.LeftBottom();
		node->textPadding = cfg.paddings.LeftBottom();
		label.Init(node->z + 1, textPosition, label.anchor, textSize, cfg.textColor, cfg.colorplus, cfg.font);
		if (node->fixedSize.x > 0) node->size = node->fixedSize;
		else node->size = label.scale * label.size + cfg.paddings.Total();
		node->RefBackground().Init(node->z, 0, 0, node->size, background, cfg.colorplus);
	}

	void Skin::SkinUpdate(Link* node) {
		if (node->children.Empty()) return;
		assert(node->children.len == 1);
		auto& cfg = link.Get(node);
		auto& label = node->RefText();
		label.Init(node->z + 1, 0, 0, node->fontSize, cfg.textColor, cfg.colorplus, cfg.font ? cfg.font : font);
		node->size = label.GetScaledSize();
	}

	void Skin::SkinUpdate(ImageButton* node) {
		if (node->children.len < 2) return;
		auto& state = imageButton.Get(node);
		node->RefIcon().colorplus = state.colorplus;
		auto& cfg = state.background;
		node->RefBackground().Init(node->z, -node->borderWidth, 0, node->size + node->borderWidth * 2, cfg, state.colorplus);
	}

	void Skin::SkinUpdate(ImageLabelButton* node) {
		if (node->children.len < 3) return;
		auto& cfg = imageLabelButton.Get(node);
		node->RefIcon().colorplus = cfg.colorplus;
		auto& background = cfg.background;
		if (node->autoMarginLeft) {
			auto& image = node->RefIcon();
			node->marginLeft = image.position.x + image.size.x * 0.5f + cfg.paddings.top;
		}
		auto& label = node->RefText();
		auto textSize = node->fontSize > 0 ? node->fontSize : node->fixedSize.y - cfg.paddings.TopBottom();
		label.Init(node->z + 1, { node->marginLeft, cfg.paddings.bottom }, label.anchor, textSize, cfg.textColor, cfg.colorplus, cfg.font);
		if (node->fixedSize.x > 0) node->size = node->fixedSize;
		else node->size = label.scale * label.size + cfg.paddings.RightTopBottom() + XY{ node->marginLeft, 0 };
		node->RefBackground().Init(node->z, 0, 0, node->size, background, cfg.colorplus);
	}

	void Skin::SkinUpdate(CheckBox* node) {
		if (node->children.len < 3) return;
		auto& cfg = checkBox.Get(node);
		auto& label = node->RefText();
		label.Init(node->z + 1, cfg.paddings.LeftBottom(), 0,
			node->size.y - cfg.paddings.TopBottom(), cfg.textColor, cfg.colorplus, cfg.font);
		XY imgSize{ node->size.y - cfg.paddings.TopBottom() };
		node->RefCheckMark().Init(node->z + 2, { node->size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 },
			node->value ? cfg.icon1 : cfg.icon0, imgSize, true, {}, RGBA8_White, cfg.colorplus);
		auto& background = cfg.background;
		node->RefBackground().Init(node->z, 0, 0, node->size, background, cfg.colorplus);
	}

	template<typename T>
	static void UpdateDropDownList(Skin& skin, T* node) {
		if (node->children.len < 3) return;
		auto& cfg = skin.dropDownList.Get(node);
		auto& label = node->RefSelectedText();
		label.Init(node->z + 1, cfg.paddings.LeftBottom(), 0,
			node->size.y - cfg.paddings.TopBottom(), cfg.textColor, cfg.colorplus, cfg.font);
		XY imgSize{ node->size.y - cfg.paddings.TopBottom() };
		node->RefArrow().Init(node->z + 2, { node->size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 }, cfg.icon, imgSize,
			true, {}, RGBA8_White, cfg.colorplus);
		auto& background = cfg.background;
		node->RefBackground().Init(node->z, 0, 0, node->size, background, cfg.colorplus);
		bool open;
		if constexpr (std::is_same_v<T, DropDownList>) open = node->children.len == 6;
		else open = node->IsOpen();
		if (open) {
			auto& popup = cfg.popup;
			node->RefPopupBackground().Set(popup, cfg.colorplus);
		}
	}

	void Skin::SkinUpdate(DropDownList* node) { UpdateDropDownList(*this, node); }
	void Skin::SkinUpdate(DropDownList2* node) { UpdateDropDownList(*this, node); }

	template<typename T>
	static void UpdateDropDownListItem(Skin& skin, T* node) {
		if (node->children.len < 2) return;
		auto& cfg = skin.dropDownListItem.Get(node);
		XY imgSize{ node->size.y - cfg.paddings.TopBottom() };
		auto markerColor = node->idx == node->owner->selectedIndex ? cfg.selectedMarkerColor : cfg.markerColor;
		node->RefSelectionMarker().Init(node->z, cfg.paddings.LeftBottom(), 0, cfg.icon, imgSize, true, {}, markerColor, cfg.colorplus);
		node->RefText().Init(node->z, cfg.paddings.LeftBottom() + XY{ imgSize.x, 0 }, 0,
			imgSize.y, cfg.textColor, cfg.colorplus, cfg.font);
	}

	void Skin::SkinUpdate(DropDownListItem* node) { UpdateDropDownListItem(*this, node); }
	void Skin::SkinUpdate(DropDownList2Item* node) { UpdateDropDownListItem(*this, node); }

	void Skin::SkinUpdate(Slider* node) {
		if (node->children.len < 5) return;
		auto& cfg = slider.Get(node);
		assert(node->value >= 0 && node->value <= 1);
		auto fontSize = node->size.y - cfg.paddings.TopBottom();
		auto& left = node->RefCaption();
		left.Init(node->z + 1, cfg.paddings.LeftBottom(), 0, fontSize, cfg.textColor, cfg.colorplus, cfg.font);
		auto& right = node->RefValueText();
		right.Init(node->z + 1, { node->size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 }, fontSize, cfg.textColor, cfg.colorplus, cfg.font);

		auto& cfgBar = cfg.bar;
		auto barMinWidth = float(cfgBar.center.x + cfgBar.center.w) * cfgBar.textureScale.x + 1;
		XY barSize{ std::max(node->widthBar * (float)node->value, barMinWidth), (node->height - cfg.paddings.TopBottom()) * 0.33f };
		XY barPos{ node->widthTxtLeft, (node->height - barSize.y) * 0.5f };
		node->RefFill().Init(node->z + 1, barPos, 0, barSize, cfgBar, cfg.colorplus);

		XY blockSize{ barSize.y * 2.f };
		XY blockPos{ node->widthTxtLeft + node->widthBar * node->value - blockSize.x * 0.5f, (node->height - blockSize.y) * 0.5f };
		auto& cfgBlock = cfg.block;
		node->RefThumb().Init(node->z + 2, blockPos, 0, blockSize, cfgBlock, cfg.colorplus);

		auto txtRight = node->valueToString(node->value);
		right.SetText(txtRight);

		auto& background = cfg.background;
		node->RefBackground().Init(node->z, 0, 0, node->size, background, cfg.colorplus);
	}

	void Skin::SkinUpdate(ColorPicker* node) {
		if (node->children.len < 1) return;
		auto& cfg = colorPicker.Get(node);
		// The control positions the label itself; the skin only supplies its appearance.
		auto& label = node->RefHexText();
		label.Init(node->z + 1, label.position, label.anchor, node->fontSize, cfg.textColor, cfg.colorplus
			, cfg.font ? cfg.font : font);
	}

	void Skin::SkinUpdate(TextInput* node) {
		auto const& cfg = textInput.Get(node);
		node->background.Set(cfg.background, cfg.colorplus);
		auto font = node->bmf ? node->bmf : cfg.font ? cfg.font : this->font;
		if (node->resolvedFont != font) {
			assert(!font || font->fontSize > 0);
			node->resolvedFont = std::move(font);
			node->ApplyText();
		}
		else node->EnsureCaretVisible();
	}

}
