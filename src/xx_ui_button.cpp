#pragma once
#include "xx_ui_button.h"
#include "xx_ui_slider.h"
#include "xx_gamebase.h"

namespace xx {

	void InteractionNode::SetFocus() {
		assert(!focused);
		focused = true;
		SetToUIHandler(true);
		FillTransRecursive();
	}

	void InteractionNode::LostFocus() {
		if (!focused) return;
		SetToUIHandler(false);
		focused = false;
		FillTransRecursive();
	}


	ButtonBase& ButtonBase::Init(int64_t z_, XY position_, XY anchor_, XY size_) {
		z = z_;
		position = position_;
		anchor = anchor_;
		size = size_;
		FillTrans();
		return *this;
	}

	int32_t ButtonBase::OnMouseDown(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT
			&& btnId_ != GLFW_MOUSE_BUTTON_RIGHT) return 0;
		if (!enabled) return 0;

		if (!scissor) {
			LostFocus();
			if (btnId_ == GLFW_MOUSE_BUTTON_LEFT) {
				onClicked();
			}
		}
		else {
			pressedInScissor = true;
		}
		return 1;
	}

	int32_t ButtonBase::OnMouseMove() {
		if (!enabled) return 0;

		auto& eb = *GameBase::instance;
		auto& uiHandler = eb.uiHandler;
		auto handlerPointer = uiHandler.TryGetPointer();

		if (handlerPointer != nullptr && handlerPointer != scissor && handlerPointer != this) {
			if (scissor || (handlerPointer->z >= z && handlerPointer->PosInArea(eb.mousePos))) return 0;
			if (eb.mouse[GLFW_MOUSE_BUTTON_LEFT]) return 0;
			if (!handlerPointer->IsBaseOf<InteractionNode>()) return 0;
			auto oldControl = static_cast<InteractionNode*>(handlerPointer);
			if (oldControl->scissor || oldControl->pressedInScissor || !oldControl->focused) return 0;
			if (handlerPointer->IsBaseOf<Slider>() && static_cast<Slider*>(handlerPointer)->blockMoving) return 0;
			// Ordinary hover may yield to a higher z; drag captures keep their handler.
			oldControl->LostFocus();
			if (uiHandler) return 0;
		}

		if (!scissor) {
			if (!focused) {
				SetFocus();
				TryRegisterAutoUpdate();
			}
		}
		else {
			if (!focused && handlerPointer != scissor) {
				SetFocus();
				TryRegisterAutoUpdate();
			}
			else if (handlerPointer == this && eb.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
				// Transfer the drag to the scroll view once the movement threshold is exceeded.
				auto d = eb.mousePos - position;
				if (d.Mag2() > 3 * 3) {
					LostFocus();
					pressedInScissor = false;
					scissor.Lock().As<MouseEventHandlerNode>()->OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
				}
			}
		}
		return 1;
	}

	int32_t ButtonBase::Update() {
		auto& eb = *GameBase::instance;
		auto& uiHandler = eb.uiHandler;
		if (!scissor) {
			if (uiHandler.TryGetPointer() != this || !MousePosInArea()) {
				LostFocus();
				return 1;
			}
		}
		else {
			if (!MousePosInArea()) {
				LostFocus();
				return 1;
			}
			else if (focused && pressedInScissor && !eb.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
				pressedInScissor = false;
				onClicked();
				return 0;
			}
		}
		return 0;
	}


	Button& Button::BeginInit(int64_t z_, XY position_, XY anchor_, XY size_) {
		z = z_;
		position = position_;
		anchor = anchor_;
		size = size_;
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		return *this;
	}

	Button& Button::Init(int64_t z_, XY position_, XY anchor_, XY size_, ButtonDefaults const& cfg) {
		return BeginInit(z_, position_, anchor_, size_).SetDefaults(cfg).Commit();
	}

	Button& Button::SetDefaults(ButtonDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		return *this;
	}

	Button& Button::Commit() {
		FillTransRecursive();
		return *this;
	}

	void Button::ApplyLayout() {
		ApplyUIState(*this, lastState, GetState());
	}
}
