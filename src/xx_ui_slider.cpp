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
			else s9.cacheValid = false;
		}
	};

	Slider& Slider::Init(int64_t z_, XY position_, XY anchor_, XY size_, double value_, SliderDefaults const& cfg) {
		return BeginInit(z_, position_, anchor_, size_, value_).SetDefaults(cfg).Commit();
	}

	Slider& Slider::BeginInit(int64_t z_, XY position_, XY anchor_, XY size_, double value_) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		assert(size_.x > 0);
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		focused = false;
		minFillWidth = 0;
		z = z_;
		position = position_;
		anchor = anchor_;
		size = size_;
		insetLeft = insetRight = 0;
		blockMoving = false;
		SetValue(value_);

		auto y = size.y * .5f;
		auto& fill = *Make<SliderFill>();
		fill.z = z + 1;
		fill.position.y = y;
		fill.anchor = { 0, .5f };
		auto& thumb = *Make<Scale9>();
		thumb.z = z + 2;
		thumb.position.y = y;
		auto& background = *Make<Scale9>();
		background.z = z;
		background.size = size;
		background.anchor = 0;
		return *this;
	}

	Slider& Slider::SetDefaults(SliderDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		auto h = size.y - cfg.paddings.TopBottom();
		RefBackground().Set(cfg.background, cfg.colorplus);
		RefFill().Set(cfg.bar, cfg.colorplus);
		RefFill().size.y = h * .33f;
		minFillWidth = float(cfg.bar.center.x + cfg.bar.center.w) * cfg.bar.textureScale.x + 1;
		RefThumb().Set(cfg.block, cfg.colorplus);
		RefThumb().size = RefFill().size.y * 2;
		return *this;
	}

	Slider& Slider::Commit() {
		assert(children.len >= 3);
		FillTransRecursive();
		return *this;
	}

	Slider& Slider::SetColorplus(float v) {
		RefBackground().s9.colorplus = RefFill().s9.colorplus = RefThumb().s9.colorplus = v;
		return *this;
	}

	void Slider::ApplyLayout() {
		if (children.len < 3) return;
		assert(value >= 0 && value <= 1);
		ApplyUIState(*this, lastState, GetState());
		auto& fill = RefFill();
		auto travel = size.x - insetRight - insetLeft;
		assert(travel > 0);
		auto x = insetLeft + float(value) * travel;
		RefThumb().position.x = x;
		fill.size.x = std::max(minFillWidth, x - fill.position.x);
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
		auto x1 = worldMinXY.x + insetLeft * worldScale.x;
		auto x2 = worldMinXY.x + (size.x - insetRight) * worldScale.x;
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
			auto interaction = static_cast<InteractionNode*>(handler);
			if (!interaction->CanYieldFocus()) return 1;
			interaction->LostFocus();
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
				if (interaction->scissor || !interaction->focused || !interaction->CanYieldFocus()) return 0;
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
