#pragma once
#include "xx_ui_button.h"
#include "xx_gamebase.h"

namespace xx {

	void InteractionNode::SetFocus() {
		assert(!focused);
		focused = true;
		SetToUIHandler(true);
		// Selection or hover may already have applied the same appearance.
		if (lastState != GetState()) FillTransRecursive();
	}

	void InteractionNode::LostFocus() {
		pressedInScissor = false;
		if (!focused) return;
		SetToUIHandler(false);
		focused = false;
		if (lastState != GetState()) FillTransRecursive();
	}


	ButtonBase& ButtonBase::Init(int64_t z_, XY position_, XY anchor_, XY size_) {
		z = z_;
		position = position_;
		anchor = anchor_;
		size = size_;
		FillTrans();
		return *this;
	}

	void ButtonBase::Click() {
		if (enabled && onClicked) onClicked();
	}

	bool ButtonBase::ExceededDragThreshold() const {
		return (GameBase::instance->mousePos - mouseDownPos).Mag2() > 3.f * 3.f;
	}

	int32_t ButtonBase::OnMouseDown(int32_t btnId_) {
		if (!enabled || !IsShown()) return 0;
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT) return btnId_ == GLFW_MOUSE_BUTTON_RIGHT;
		if (!scissor) {
			LostFocus();
			Click();
			return 1;
		}

		// A press may arrive without a preceding hover, e.g. on moving content.
		auto& g = *GameBase::instance;
		if (auto handler = g.uiHandler.Lock(); handler && handler.pointer != this) {
			if (g.mouse[GLFW_MOUSE_BUTTON_LEFT] || !handler->IsBaseOf<InteractionNode>()) return 1;
			auto other = static_cast<InteractionNode*>(handler.pointer);
			if (!other->CanYieldFocus()) return 1;
			other->LostFocus();
			if (g.uiHandler || !g.IsUIInputAllowed(this)) return 1;
		}
		mouseDownPos = g.mousePos;
		pressedInScissor = true;
		if (!focused) SetFocus();
		else SetToUIHandler(true);
		TryRegisterAutoUpdate();
		return 1;
	}

	int32_t ButtonBase::OnMouseMove() {
		auto& eb = *GameBase::instance;
		auto& uiHandler = eb.uiHandler;
		auto handlerPointer = uiHandler.TryGetPointer();
		if (pressedInScissor) {
			if (!enabled || !IsShown() || handlerPointer != this || !eb.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
				LostFocus();
			}
			else if (ExceededDragThreshold()) {
				auto origin = mouseDownPos;
				auto view = scissor.Lock();
				LostFocus();
				if (view && !uiHandler) view->OnDescendantDrag(origin);
			}
			else if (!MousePosInArea()) LostFocus();
			return 1;
		}
		if (!enabled || !IsShown()) return 0;

		if (handlerPointer != nullptr && handlerPointer != scissor && handlerPointer != this) {
			if (scissor || (handlerPointer->z >= z && handlerPointer->PosInArea(eb.mousePos))) return 0;
			if (eb.mouse[GLFW_MOUSE_BUTTON_LEFT]) return 0;
			if (!handlerPointer->IsBaseOf<InteractionNode>()) return 0;
			auto oldControl = static_cast<InteractionNode*>(handlerPointer);
			if (oldControl->scissor || !oldControl->focused || !oldControl->CanYieldFocus()) return 0;
			// Ordinary hover may yield to a higher z; drag captures keep their handler.
			oldControl->LostFocus();
			if (uiHandler) return 0;
		}

		if (!focused && (!scissor || handlerPointer != scissor)) {
			SetFocus();
			TryRegisterAutoUpdate();
		}
		return 1;
	}

	int32_t ButtonBase::OnMouseUp(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || !pressedInScissor) return 0;
		auto& g = *GameBase::instance;
		auto clicked = focused && scissor && g.uiHandler.TryGetPointer() == this
			&& g.IsUIInputAllowed(this) && MousePosInArea() && !ExceededDragThreshold();
		LostFocus();
		if (clicked) Click();
		return 1;
	}

	int32_t ButtonBase::Update() {
		auto& g = *GameBase::instance;
		// A missed release cancels the press. Only OnMouseUp can commit it.
		if (g.uiHandler.TryGetPointer() != this || !MousePosInArea()
			|| (scissor && !g.IsUIInputAllowed(this))
			|| (pressedInScissor && (!scissor || !g.mouse[GLFW_MOUSE_BUTTON_LEFT]))) {
			LostFocus();
			return 1;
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
