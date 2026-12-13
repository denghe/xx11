#pragma once
#include "xx_ui_slider.h"
#include "xx_gamebase.h"
#include "xx_glfw.h"

namespace xx {

	// S9 normally interprets zero width as the width of the source frame.
	// An empty fill must draw nothing and must preserve the caller's visible flag.
	struct SliderFill : Scale9 {
		void TransUpdate() override {
			if (size.x > 0) Scale9::TransUpdate();
			else s9.cacheValid = s9.borderCacheValid = false;
		}
	};

	Slider& Slider::Init(int64_t z_, XY position_, XY anchor_, float height_,
		float widthTxtLeft_, float widthBar_, float widthTxtRight_, double value_) {
		BeginInit(z_, position_, anchor_, height_, widthTxtLeft_, widthBar_, widthTxtRight_, value_);
		followDefaults = true;
		return Commit();
	}

	Slider& Slider::BeginInit(int64_t z_, XY position_, XY anchor_, float height_,
		float widthTxtLeft_, float widthBar_, float widthTxtRight_, double value_) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		assert(widthBar_ > 0);
		followDefaults = false;
		focused = wasFocused = false;
		minFillWidth = 0;
		z = z_;
		position = position_;
		anchor = anchor_;
		height = height_;
		widthTxtLeft = widthTxtLeft_;
		widthBar = widthBar_;
		widthTxtRight = widthTxtRight_;
		blockMoving = false;
		SetValue(value_);
		size = { widthTxtLeft + widthBar + widthTxtRight, height };

		auto y = height * .5f;
		auto& caption = *Make<Label>();
		caption.z = z + 1;
		caption.anchor = { 0, .5f };
		caption.position.y = y;
		caption.color = RGBA8_White;
		auto& fill = *Make<SliderFill>();
		fill.z = z + 1;
		fill.position = { widthTxtLeft, y };
		fill.anchor = { 0, .5f };
		auto& thumb = *Make<Scale9>();
		thumb.z = z + 2;
		thumb.position.y = y;
		auto& label = *Make<Label>();
		label.z = z + 1;
		label.anchor = { 1, .5f };
		label.position = { size.x, y };
		label.color = RGBA8_White;
		auto& background = *Make<Scale9>();
		background.z = z;
		background.size = size;
		background.anchor = 0;
		return *this;
	}

	Slider& Slider::SetDefaults(SliderDefaults const& cfg) {
		auto h = height - cfg.paddings.TopBottom();
		auto const& font = cfg.font ? cfg.font : skin->font;
		auto setLabel = [&](Label& label, XY pos, XY anchor) {
			label.position = pos;
			label.anchor = anchor;
			label.color = cfg.textColor;
			label.colorplus = cfg.colorplus;
			if (label.bmf != font || label.fontSize != h) {
				label.bmf = font;
				label.fontSize = h;
				label.RebuildGlyphs();
			}
		};
		setLabel(RefCaption(), cfg.paddings.LeftBottom(), 0);
		setLabel(RefValueText(), { size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 });
		RefBackground().Set(cfg.background, cfg.colorplus);
		RefFill().Set(cfg.bar, cfg.colorplus);
		RefFill().size.y = h * .33f;
		minFillWidth = float(cfg.bar.center.x + cfg.bar.center.w) * cfg.bar.textureScale.x + 1;
		RefThumb().Set(cfg.block, cfg.colorplus);
		RefThumb().size = RefFill().size.y * 2;
		return *this;
	}

	Slider& Slider::Commit() {
		assert(children.len >= 5);
		displayedValue = -1;
		if (!followDefaults) RefCaption().RebuildGlyphs();
		FillTransRecursive();
		return *this;
	}

	void Slider::ApplyLayout() {
		if (children.len < 5) return;
		assert(value >= 0 && value <= 1);
		if (followDefaults) {
			SetDefaults(skin->slider.Get(this));
			RefBackground().size = size;
			RefBackground().z = z;
			RefFill().z = RefCaption().z = RefValueText().z = z + 1;
			RefThumb().z = z + 2;
			RefFill().position = { widthTxtLeft, height * .5f };
			RefThumb().position.y = height * .5f;
		}
		else if (focused != wasFocused) {
			wasFocused = focused;
			if (onFocusChanged) onFocusChanged(*this);
		}
		auto& fill = RefFill();
		auto x = widthTxtLeft + float(value) * widthBar;
		RefThumb().position.x = x;
		fill.size.x = std::max(minFillWidth, x - fill.position.x);
		if (displayedValue != value) {
			auto& label = RefValueText();
			label.text.clear();
			if (label.bmf && valueToString) StringU8ToU32(label.text, valueToString(value));
			label.RebuildGlyphs();
			displayedValue = value;
		}
	}

	Slider& Slider::SetValue(double v) {
		value = valueBak = v;
		return *this;
	}

	Slider& Slider::SetValueEx(double v) {
		SetValue(v);
		FillTransRecursive();
		onChanged(v);
		return *this;
	}

	void Slider::DragEnd() {
		if (!blockMoving) return;
		blockMoving = false;
		if (valueBak != value) {
			valueBak = value;
			onChanged(value);
		}
	}

	void Slider::MousePos2Value() {
		auto mx = GameBase::instance->mousePos.x;
		auto x1 = worldMinXY.x + widthTxtLeft * worldScale.x;
		auto x2 = worldMinXY.x + (widthTxtLeft + widthBar) * worldScale.x;
		assert(x2 > x1);
		if (mx <= x1) {
			value = 0;
		}
		else if (mx >= x2) {
			value = 1;
		}
		else {
			value = (mx - x1) / (x2 - x1);
		}
		FillTransRecursive();
		blockMoving = true;
	}

	void Slider::SetFocus() {
		// Both hover and a press without a preceding mouse move need leave/drag updates.
		TryRegisterAutoUpdate();
		InteractionNode::SetFocus();
	}

	int32_t Slider::OnMouseDown(int32_t btnId_) {
		if (!enabled || !visible) return 0;
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT) return 0;
		auto& g = *GameBase::instance;
		if (auto handler = g.uiHandler.TryGetPointer(); handler && handler != this) {
			for (int32_t i = 0; i <= GLFW_MOUSE_BUTTON_LAST; ++i) {
				if (g.mouse[i]) return 1;
			}
			if (!handler->IsBaseOf<InteractionNode>()) return 1;
			if (handler->IsBaseOf<Slider>() && static_cast<Slider*>(handler)->blockMoving) return 1;
			static_cast<InteractionNode*>(handler)->LostFocus();
			if (g.uiHandler) return 1;
		}
		if (!focused) SetFocus();
		else SetToUIHandler(true);
		MousePos2Value();
		return 1;
	}

	int32_t Slider::OnMouseMove() {
		if (!enabled || !visible) return 0;
		auto& g = *GameBase::instance;
		auto handler = g.uiHandler.TryGetPointer();
		if (handler != this) {
			for (int32_t i = 0; i <= GLFW_MOUSE_BUTTON_LAST; ++i) {
				if (g.mouse[i]) return 0;
			}
			if (handler) {
				if (scissor || handler == scissor || (handler->z >= z && handler->PosInArea(g.mousePos))) return 0;
				if (!handler->IsBaseOf<InteractionNode>()) return 0;
				auto interaction = static_cast<InteractionNode*>(handler);
				if (interaction->scissor || interaction->pressedInScissor || !interaction->focused) return 0;
				if (handler->IsBaseOf<Slider>() && static_cast<Slider*>(handler)->blockMoving) return 0;
				interaction->LostFocus();
				if (g.uiHandler) return 0;
			}
		}
		if (!focused) SetFocus();
		return 1;
	}

	int32_t Slider::Update() {
		auto& g = *GameBase::instance;
		bool active = true;
		for (Node* node = this; node; node = node->parent.TryGetPointer()) {
			if (!node->enabled || !node->IsShown()) {
				active = false;
				break;
			}
		}
		if (!active || g.uiHandler.TryGetPointer() != this) {
			SetToUIHandler(false);
			LostFocus();
			DragEnd();
			// Focus or change callbacks may already have started another interaction.
			return !focused && !blockMoving;
		}

		if (blockMoving && g.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
			if (!focused) SetFocus();
			MousePos2Value();
			if (callbackWhenBlockMoving && valueBak != value) {
				valueBak = value;
				onChanged(value);
				FillTransRecursive();
			}
			return 0;
		}

		// Releasing a drag inside the control returns to ordinary hover.
		DragEnd();
		if (blockMoving) return 0;
		if (g.uiHandler.TryGetPointer() == this && MousePosInArea() && PosInScissor(g.mousePos)) {
			if (!focused) SetFocus();
		}
		else {
			SetToUIHandler(false);
			LostFocus();
		}
		return !focused && !blockMoving;
	}
}
