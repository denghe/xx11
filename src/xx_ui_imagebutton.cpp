#include "xx_ui_imagebutton.h"

namespace xx {

	ImageButton& ImageButton::Init(int64_t z_, XY position_, XY anchor_, float borderWidth_,
		Frame frame_, XY fixedSize_, bool keepAspect_, ImageButtonDefaults const& cfg) {
		return BeginInit(z_, position_, anchor_, borderWidth_, std::move(frame_), fixedSize_, keepAspect_)
			.SetDefaults(cfg).Commit();
	}

	ImageButton& ImageButton::BeginInit(int64_t z_, XY position_, XY anchor_, float borderWidth_,
		Frame frame_, XY fixedSize_, bool keepAspect_) {
		assert(children.Empty());
		assert(IsBaseOf<ImageButton>());
		focused = false;
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		z = z_;
		position = position_;
		anchor = anchor_;
		size = fixedSize_.IsZeroSimple() ? frame_.Size() : fixedSize_;
		Make<Image>()->Init(z + 1, 0, 0, std::move(frame_), size, keepAspect_);
		auto& bg = *Make<Scale9>();
		bg.z = z;
		bg.position = -borderWidth_;
		bg.anchor = 0;
		bg.size = size - bg.position * 2;
		return *this;
	}

	ImageButton& ImageButton::SetDefaults(ImageButtonDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		RefBackground().Set(cfg.background, cfg.colorplus);
		RefIcon().colorplus = cfg.colorplus;
		return *this;
	}

	ImageButton& ImageButton::SetColorplus(float v) {
		RefIcon().colorplus = RefBackground().s9.colorplus = v;
		return *this;
	}

	ImageButton& ImageButton::Commit() {
		FillTransRecursive();
		return *this;
	}

	void ImageButton::ApplyLayout() {
		if (children.len < 2) return;
		ApplyUIState(*this, lastState, GetState());
		auto& bg = RefBackground();
		bg.size = size - bg.position * 2;
	}
}
