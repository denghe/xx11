#include "xx_ui_labelbutton.h"

namespace xx {

	LabelButton& LabelButton::Init(int64_t z_, XY position_, XY anchor_, float fontSize_, XY fixedSize_,
		LabelButtonDefaults const& cfg) {
		return BeginInit(z_, position_, anchor_, fontSize_, fixedSize_).SetDefaults(cfg).Commit();
	}

	LabelButton& LabelButton::BeginInit(int64_t z_, XY position_, XY anchor_, float fontSize_, XY fixedSize_) {
		assert(children.Empty());
		assert(IsBaseOf<LabelButton>());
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
		paddingSize = {};
		auto& label = *Make<Label>();
		label.z = z + 1;
		label.anchor = 0;
		label.color = RGBA8_White;
		label.fontSize = autoFontSize ? size.y : fontSize_;
		auto& bg = *Make<Scale9>();
		bg.z = z;
		bg.anchor = 0;
		bg.size = size;
		return *this;
	}

	LabelButton& LabelButton::SetDefaults(LabelButtonDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		auto& label = RefText();
		label.bmf = cfg.font ? cfg.font : GameBase::instance->uiDefaults.font;
		label.color = cfg.textColor;
		label.colorplus = cfg.colorplus;
		RefBackground().Set(cfg.background, cfg.colorplus);
		return SetPaddings(cfg.paddings);
	}

	LabelButton& LabelButton::SetPaddings(Paddings const& paddings) {
		auto& label = RefText();
		paddingSize = paddings.Total();
		label.position = paddings.LeftBottom();
		if (autoFontSize) label.fontSize = size.y - paddingSize.y;
		return *this;
	}

	LabelButton& LabelButton::SetColorplus(float v) {
		RefText().colorplus = RefBackground().s9.colorplus = v;
		return *this;
	}

	LabelButton& LabelButton::Commit() {
		RefText().RebuildGlyphs();
		FillTransRecursive();
		return *this;
	}

	void LabelButton::ApplyLayout() {
		if (children.len < 2) return;
		ApplyUIState(*this, lastState, GetState());
		if (autoWidth || autoHeight) {
			auto measured = RefText().GetScaledSize() + paddingSize;
			if (autoWidth) size.x = measured.x;
			if (autoHeight) size.y = measured.y;
		}
		RefBackground().size = size;
	}
}
