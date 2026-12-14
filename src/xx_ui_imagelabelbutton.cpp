#include "xx_ui_imagelabelbutton.h"

namespace xx {

	ImageLabelButton& ImageLabelButton::Init(int64_t z_, XY position_, XY anchor_, float fontSize_, float marginLeft_, XY fixedSize_,
		ImageLabelButtonDefaults const& cfg) {
		return BeginInit(z_, position_, anchor_, fontSize_, marginLeft_, fixedSize_).SetDefaults(cfg).Commit();
	}

	ImageLabelButton& ImageLabelButton::BeginInit(int64_t z_, XY position_, XY anchor_, float fontSize_, float marginLeft_, XY fixedSize_) {
		assert(children.Empty());
		assert(IsBaseOf<ImageLabelButton>());
		assert(fontSize_ > 0 || fixedSize_.y > 0);
		focused = false;
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		z = z_;
		position = position_;
		anchor = anchor_;
		size = fixedSize_;
		autoWidth = size.x <= 0;
		autoHeight = size.y <= 0;
		autoFontSize = fontSize_ <= 0;
		paddings = {};
		auto& label = *Make<Label>();
		label.z = z + 1;
		label.anchor = 0;
		label.color = RGBA8_White;
		label.fontSize = autoFontSize ? size.y : fontSize_;
		autoMarginLeft = marginLeft_ == 0;
		label.position.x = marginLeft_;
		auto& icon = *Make<Image>();
		icon.z = z + 2;
		icon.color = RGBA8_White;
		auto& bg = *Make<Scale9>();
		bg.z = z;
		bg.anchor = 0;
		bg.size = size;
		return *this;
	}

	ImageLabelButton& ImageLabelButton::SetDefaults(ImageLabelButtonDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		auto& label = RefText();
		paddings = cfg.paddings;
		if (autoFontSize) label.fontSize = size.y - paddings.TopBottom();
		RefIcon().colorplus = cfg.colorplus;
		if (autoMarginLeft) label.position.x = RefIcon().position.x + RefIcon().size.x * .5f + paddings.top;
		label.position.y = paddings.bottom;
		label.bmf = cfg.font ? cfg.font : GameBase::instance->uiDefaults.font;
		label.color = cfg.textColor;
		label.colorplus = cfg.colorplus;
		RefBackground().Set(cfg.background, cfg.colorplus);
		return *this;
	}

	ImageLabelButton& ImageLabelButton::SetColorplus(float v) {
		RefText().colorplus = RefIcon().colorplus = RefBackground().s9.colorplus = v;
		return *this;
	}

	ImageLabelButton& ImageLabelButton::Commit() {
		RefText().RebuildGlyphs();
		FillTransRecursive();
		return *this;
	}

	void ImageLabelButton::ApplyLayout() {
		if (children.len < 3) return;
		ApplyUIState(*this, lastState, GetState());
		if (autoWidth || autoHeight) {
			auto& label = RefText();
			auto measured = label.GetScaledSize() + paddings.RightTopBottom();
			if (autoWidth) size.x = measured.x + label.position.x;
			if (autoHeight) size.y = measured.y;
		}
		RefBackground().size = size;
	}

	ImageLabelButton& ImageLabelButton::SetIcon(Frame frame_, XY fixedSize_, XY offset_, bool keepAspect_) {
		auto& icon = RefIcon();
		icon.frame = std::move(frame_);
		icon.size = fixedSize_.IsZeroSimple() ? icon.frame.Size() : fixedSize_;
		icon.position = offset_;
		icon.RebuildScale(keepAspect_);
		if (autoMarginLeft) RefText().position.x = offset_.x + icon.size.x * .5f + paddings.top;
		if (lastState != UIState::Unknown) FillTransRecursive();
		return *this;
	}
}
