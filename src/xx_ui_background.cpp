#include "xx_ui_background.h"
#include "xx_gamebase.h"

namespace xx {

	Background& Background::Init(int64_t z_, Weak<Node> contentArea_) {
		escHandler = true;
		content = std::move(contentArea_);
		InitDerived<Background>(z_, 0, 0.5f);
		TryRegisterLayoutUpdate();
		return *this;
	}

	void Background::TransUpdate() {
		// The parent controls lifetime and input eligibility, but the hit area is in screen space.
		auto& g = *GameBase::instance;
		scissor.Reset();
		worldScale = 1;
		worldMinXY = g.worldMinXY;
		worldMaxXY = g.worldMaxXY;
		size = worldSize = worldMaxXY - worldMinXY;
		MouseEventHandlerNode::TransUpdate();
	}

	void Background::UpdateLayout() {
		auto& g = *GameBase::instance;
		if (scissor || worldMinXY != g.worldMinXY || worldMaxXY != g.worldMaxXY) FillTrans();
	}

	void Background::RequestDismiss(DismissReason reason) {
		// The callback may detach this node or replace the callback itself.
		auto keepAlive = WeakFromThis(this).Lock();
		if (auto callback = onDismiss) callback(reason);
		else if (auto fallback = onOutsideClicked) fallback();
	}

	int32_t Background::OnMouseDown(int32_t btnId_) {
		if (btnId_ == GLFW_MOUSE_BUTTON_LEFT && (!content || !content->PosInArea(GameBase::instance->mousePos))) {
			RequestDismiss(DismissReason::OutsideClick);
		}
		return 1;	// swallow
	}

	int32_t Background::OnMouseMove() {
		return 1;	// swallow
	}

	void Background::HandleESC() {
		RequestDismiss(DismissReason::Escape);
	}

}
