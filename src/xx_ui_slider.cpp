#pragma once
#include "xx_ui_slider.h"
#include "xx_gamebase.h"
#include "xx_glfw.h"

namespace xx {

	Slider& Slider::Init(int32_t z_, XY position_, XY anchor_
		, float height_
		, float widthTxtLeft_, float widthBar_, float widthTxtRight_
		, double value_
	)
	{
		assert(children.Empty());
		assert(typeId == cTypeId);
		focused = false;
		z = z_;
		position = position_;
		anchor = anchor_;
		height = height_;
		widthTxtLeft = widthTxtLeft_;
		widthBar = widthBar_;
		widthTxtRight = widthTxtRight_;
		blockMoving = false;
		value = valueBak = value_;
		assert(value >= 0 && value <= 1);
		size = { widthTxtLeft + widthBar + widthTxtRight, height };
		FillTrans();

		auto& cfg = skin->slider.Get(this);
		auto fontSize = size.y - cfg.paddings.TopBottom();
		Make<Label>()->Init(z + 1, cfg.paddings.LeftBottom(), 0, fontSize, RGBA8_White, cfg.colorplus, cfg.font);
		Make<Scale9>();
		Make<Scale9>();
		Make<Label>()->Init(z + 1, { size.x - cfg.paddings.right,  cfg.paddings.bottom }, { 1, 0 }, fontSize, RGBA8_White, cfg.colorplus, cfg.font);
		Make<Scale9>();
		FillTransRecursive();
		TryRegisterAutoUpdate();
		return *this;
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
			onChanged(value);
			valueBak = value;
		}
	}

	void Slider::MousePos2Value() {
		auto mx = GameBase::instance->mousePos.x;
		auto x1 = worldMinXY.x + widthTxtLeft * worldScale.x;
		auto x2 = worldMinXY.x + (widthTxtLeft + widthBar) * worldScale.x;
		assert(worldMaxXY.x > x1);
		assert(worldMaxXY.x > x2);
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
			if (!node->enabled || !node->visible) {
				active = false;
				break;
			}
		}
		if (!active || g.uiHandler.TryGetPointer() != this) {
			SetToUIHandler(false);
			LostFocus();
			DragEnd();
			return 0;
		}

		if (blockMoving && g.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
			if (!focused) SetFocus();
			MousePos2Value();
			if (callbackWhenBlockMoving && valueBak != value) {
				onChanged(value);
				valueBak = value;
				FillTransRecursive();
			}
			return 0;
		}

		// Releasing a drag inside the control returns to ordinary hover.
		DragEnd();
		if (g.uiHandler.TryGetPointer() == this && MousePosInArea() && PosInScissor(g.mousePos)) {
			if (!focused) SetFocus();
		}
		else {
			SetToUIHandler(false);
			LostFocus();
		}
		return 0;
	}
}
