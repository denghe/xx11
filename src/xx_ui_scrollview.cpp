#pragma once
#include "xx_ui_scrollview.h"
#include "xx_ui_logview.h"
#include "xx_gamebase.h"
#include "xx_ui_button.h"
#include "xx_ui_background.h"
#include "xx_glfw.h"

namespace xx {

	static bool IsScrollKeyboardHandlerForScrollView(MouseEventHandlerNode const* handler) {
		return handler && (handler->IsBaseOf<ScrollView>() || handler->IsBaseOf<ScrollBarBase>() || handler->IsBaseOf<LogView>());
	}

	void ScrollView::Init(int64_t z_, XY const& position_, XY const& anchor_, XY const& scale_, XY const& size_, XY const& contentSize_,
		ScrollViewDefaults const& defaults_) {
		SetToUIHandler(false);
		StopInertia();
		draggingContent = false;
		if (GameBase::instance->uiKeyboardHandler.TryGetPointer() == this) {
			GameBase::instance->SetUIKeyboardHandler({});
		}
		focused = false;
		hovered = false;
		for (auto& bar : scrollBars) {
			if (bar) bar->SetToUIHandler(false);
			bar.Reset();
		}
		background.Reset();
		scrollBarEnabled[0] = scrollBarEnabled[1] = false;
		Node::InitDerived<ScrollView>(z_, position_, anchor_, scale_, size_);
		children.Clear();
		auto&& c = Make<Node>();	// children[0] is the content node.
		c->scissor = WeakFromThis(this);
		CalcDragLimit(contentSize_);
		c->Init(z_, basePos + dragLimit, {}, { 1,1 }, contentSize_);
		background = Make<Scale9>();
		background->inParentArea = false;
		background->scissor = WeakFromThis(this);
		SetDefaults(defaults_);
		TryRegisterAutoUpdate();
		TryRegisterLayoutUpdate();
	}

	ScrollView& ScrollView::SetDefaults(ScrollViewDefaults const& cfg) {
		assert(background);
		barDefaults = cfg;
		backgroundPaddings = cfg.backgroundPaddings;
		background->Set(cfg.background, cfg.colorplus);
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		for (auto& bar : scrollBars) {
			if (bar) bar->SetDefaults(barDefaults);
		}
		UpdateBackground();
		UpdateScrollBars();
		return *this;
	}

	void ScrollView::TransUpdate() {
		MouseEventHandlerNode::TransUpdate();
		scrollBarsDirty = true;
		UpdateBackground();
		UpdateScrollBars();
	}

	void ScrollView::UpdateBackground() {
		if (!background) return;
		ApplyUIState(*this, lastState, GetState());
		background->size = size + backgroundPaddings.Total();
		background->position = anchor * background->size - backgroundPaddings.LeftBottom();
		background->anchor = anchor;
		background->visible = visible;
		background->enabled = enabled;
		background->alpha = alpha;
		background->z = z == std::numeric_limits<int64_t>::min() ? z : z - 1;
		background->FillTrans();
	}

	ScrollView& ScrollView::SetMouseWheelSpeed(float multiplier_) {
		mouseWheelY = cMouseWheelBaseSpeed * std::max(0.f, multiplier_);
		return *this;
	}

	ScrollView& ScrollView::SetInertiaEnabled(bool enabled_) {
		inertiaEnabled = enabled_;
		if (!enabled_) StopInertia();
		return *this;
	}

	ScrollView& ScrollView::SetScissorEnabled(bool enabled_) {
		scissorEnabled = enabled_;
		return *this;
	}

	void ScrollView::StopInertia() {
		inertiaVelocity = {};
		dragSamples.clear();
		dragSampleDuration = 0.0;
	}

	void ScrollView::RecordDragSample(XY movement, float duration) {
		dragSamples.push_back({ movement, duration });
		dragSampleDuration += duration;
		while (dragSampleDuration > cDragSampleWindow && !dragSamples.empty()) {
			auto excess = dragSampleDuration - cDragSampleWindow;
			auto& oldest = dragSamples.front();
			if (oldest.duration <= excess) {
				dragSampleDuration -= oldest.duration;
				dragSamples.pop_front();
			}
			else {
				// Preserve only the portion of this sample inside the trailing window.
				oldest.movement *= float((oldest.duration - excess) / oldest.duration);
				oldest.duration -= excess;
				dragSampleDuration = cDragSampleWindow;
			}
		}
	}

	ScrollView& ScrollView::SetHorizontalScrollBarEnabled(bool enabled_, float height_) {
		return SetScrollBarEnabled(0, enabled_, height_);
	}

	ScrollView& ScrollView::SetVerticalScrollBarEnabled(bool enabled_, float width_) {
		return SetScrollBarEnabled(1, enabled_, width_);
	}

	ScrollView& ScrollView::SetHorizontalScrollBarAlpha(float alpha_) {
		return SetScrollBarAlpha(0, alpha_);
	}

	ScrollView& ScrollView::SetVerticalScrollBarAlpha(float alpha_) {
		return SetScrollBarAlpha(1, alpha_);
	}

	ScrollView& ScrollView::SetScrollBarAlpha(int32_t axis, float alpha_) {
		auto alpha = std::clamp(alpha_, 0.f, 1.f);
		if (scrollBarAlpha[axis] == alpha) return *this;
		scrollBarAlpha[axis] = alpha;
		UpdateScrollBars();
		return *this;
	}

	ScrollView& ScrollView::SetScrollBarEnabled(int32_t axis, bool enabled_, float thickness_) {
		assert(!children.Empty());
		auto& thickness = axis == 0 ? scrollBarHeight : scrollBarWidth;
		if (scrollBarEnabled[axis] == enabled_ && (thickness_ < 0.f || thickness == thickness_)
			&& (!enabled_ || scrollBars[axis])) return *this;
		if (thickness_ >= 0.f) {
			thickness = thickness_;
		}
		scrollBarEnabled[axis] = enabled_;
		if (enabled_ && !scrollBars[axis]) {
			auto bar = Make<ScrollBar>();
			bar->scissor = WeakFromThis(this);
			bar->vertical = axis == 1;
			bar->InitDerived<ScrollBar>(z, {}, {}, { 1, 1 }, {});
			bar->Make<Scale9>();
			bar->Make<Scale9>();
			bar->SetDefaults(barDefaults);
			bar->TryRegisterAutoUpdate();
			scrollBars[axis] = bar;
		}
		UpdateScrollBars();
		return *this;
	}

	void ScrollView::UpdateScrollBars() {
		if (children.Empty()) return;
		if (!scrollBars[0] && !scrollBars[1]) {
			scrollBarsDirty = false;
			return;
		}
		// Visibility and z are written before FillTrans; keep all layout work live.
		GameBase::UIHoverCacheSuspension hoverScope(*GameBase::instance);
		auto const& cfg = barDefaults;
		auto width = std::max(0.f, std::min(scrollBarWidth < 0.f ? cfg.scrollBarWidth : scrollBarWidth, size.x));
		auto height = std::max(0.f, std::min(scrollBarHeight < 0.f ? cfg.scrollBarHeight : scrollBarHeight, size.y));
		bool shown[2]{ scrollBarEnabled[0] && dragLimit.x < 0 && height > 0,
			scrollBarEnabled[1] && dragLimit.y < 0 && width > 0 };

		// Bars must win hit testing even when content contains higher-z buttons.
		auto barZ = z;
		auto findMaxZ = [&](auto&& self, Node* node) -> void {
			barZ = std::max(barZ, node->z);
			for (auto& child : node->children) self(self, child.pointer);
		};
		findMaxZ(findMaxZ, children[0].pointer);
		if (barZ < std::numeric_limits<int64_t>::max()) ++barZ;
		for (int32_t axis = 0; axis < 2; ++axis) {
			auto bar = scrollBars[axis].TryGetPointer();
			if (!bar) continue;
			auto vertical = axis == 1;
			auto thickness = vertical ? width : height;
			auto length = vertical ? size.y - (shown[0] ? height : 0.f)
				: size.x - (shown[1] ? width : 0.f);
			bar->SetVisibleRecursive(visible && shown[axis] && length > 0);
			bar->SetEnabledRecursive(enabled && bar->visible);
			bar->SetAlphaRecursive(alpha * std::clamp(scrollBarAlpha[axis] < 0.f ? (axis == 0 ? cfg.scrollBarHorizontalAlpha : cfg.scrollBarVerticalAlpha) : scrollBarAlpha[axis], 0.f, 1.f));
			if (!bar->enabled) {
				bar->dragging = false;
				bar->SetToUIHandler(false);
			}
			bar->z = barZ;
			bar->position = vertical ? XY{ size.x - width, shown[0] ? height : 0.f } : XY{};
			bar->size = bar->visible ? (vertical ? XY{ width, length } : XY{ length, height }) : XY{};
			if (!bar->visible) {
				bar->FillTrans();
				continue;
			}
			auto contentLength = vertical ? children[0]->size.y : children[0]->size.x;
			auto viewLength = vertical ? size.y : size.x;
			bar->thumbLength = std::clamp(length * viewLength / contentLength,
				std::min(thickness * 2.f, length * 0.5f), length);
			auto value = vertical ? (children[0]->position.y - basePos.y) / dragLimit.y
				: children[0]->position.x / dragLimit.x;
			bar->thumbOffset = (length - bar->thumbLength) * std::clamp(value, 0.f, 1.f);
			bar->LayoutParts();
			bar->FillTrans();
		}
		scrollBarsDirty = false;
	}

	void ScrollBarBase::SetDefaults(ScrollBarDefaults const& cfg) {
		onStateChanged = cfg.onBarStateChanged;
		lastState = UIState::Unknown;
		baseColorplus = std::max(0.f, cfg.scrollBarColorplus);
		RefTrack().Set(cfg.scrollBarTrack, baseColorplus);
		RefThumb().Set(cfg.scrollBarThumb, baseColorplus);
	}

	void ScrollBarBase::SetColorplus(float multiplier) {
		RefTrack().s9.colorplus = RefThumb().s9.colorplus = baseColorplus * multiplier;
	}

	void ScrollBarBase::LayoutParts() {
		auto& track = RefTrack();
		auto& thumb = RefThumb();
		track.z = z;
		track.anchor = {};
		track.size = size;
		thumb.z = z < std::numeric_limits<int64_t>::max() ? z + 1 : z;
		thumb.anchor = {};
		thumb.position = vertical ? XY{ 0, thumbOffset } : XY{ thumbOffset, 0 };
		thumb.size = vertical ? XY{ size.x, thumbLength } : XY{ thumbLength, size.y };
	}

	void ScrollBarBase::RefreshParts(bool force) {
		auto state = !enabled || (parent && !parent->enabled) ? UIState::Disabled
			: focused ? UIState::Highlight : UIState::Normal;
		if (!force && state == lastState) return;
		ApplyUIState(*this, lastState, state);
		RefTrack().FillTrans();
		RefThumb().FillTrans();
	}

	void ScrollView::ScrollBar::TransUpdate() {
		MouseEventHandlerNode::TransUpdate();
		UpdateAppearance(true);
	}

	void ScrollView::ScrollBar::UpdateAppearance(bool force) {
		// InitDerived fills the transform before the track and thumb are created.
		if (children.len < 2) return;
		auto& g = *GameBase::instance;
		auto captured = dragging && g.uiHandler.TryGetPointer() == this && g.mouse[GLFW_MOUSE_BUTTON_LEFT];
		focused = enabled && visible && parent && parent->enabled && parent->visible
			&& (MousePosInArea() || captured);
		RefreshParts(force);
	}

	void ScrollView::ScrollBar::MousePos2Value() {
		auto& view = *static_cast<ScrollView*>(parent.GetPointer());
		auto length = (vertical ? size.y : size.x) - thumbLength;
		if (length <= 0 || worldScale.x == 0 || worldScale.y == 0) return;
		auto pos = ToLocalPos(GameBase::instance->mousePos);
		auto value = std::clamp(((vertical ? pos.y : pos.x) - dragOffset) / length, 0.f, 1.f);
		auto contentPos = view.children[0]->position;
		if (vertical) contentPos.y = view.basePos.y + view.dragLimit.y * value;
		else contentPos.x = view.dragLimit.x * value;
		view.UpdateContentPosition(contentPos);
	}

	int32_t ScrollView::ScrollBar::OnMouseDown(int32_t btnId_) {
		if (!enabled || !visible || btnId_ != GLFW_MOUSE_BUTTON_LEFT || !MousePosInArea()) return 0;
		auto& g = *GameBase::instance;
		if (auto handler = g.uiHandler.TryGetPointer(); handler && handler != this) {
			if (g.mouse[GLFW_MOUSE_BUTTON_LEFT]) return 1;
			if (handler->IsBaseOf<InteractionNode>()) {
				auto interaction = static_cast<InteractionNode*>(handler);
				interaction->pressedInScissor = false;
				interaction->LostFocus();
			}
		}
		static_cast<ScrollView*>(parent.GetPointer())->StopInertia();
		auto pos = ToLocalPos(g.mousePos);
		auto coordinate = vertical ? pos.y : pos.x;
		dragOffset = coordinate >= thumbOffset && coordinate <= thumbOffset + thumbLength
			? coordinate - thumbOffset : thumbLength * 0.5f;
		dragging = true;
		SetToUIHandler(true);
		MousePos2Value();
		return 1;
	}

	int32_t ScrollView::ScrollBar::OnMouseMove() {
		if (!enabled || !visible) return 0;
		UpdateAppearance();
		auto& g = *GameBase::instance;
		if (auto handler = g.uiHandler.TryGetPointer(); handler && handler != this) {
			for (int32_t i = 0; i <= GLFW_MOUSE_BUTTON_LAST; ++i) {
				if (g.mouse[i]) return 0;
			}
			if (!handler->IsBaseOf<ButtonBase>()) return 0;
			static_cast<ButtonBase*>(handler)->pressedInScissor = false;
			static_cast<ButtonBase*>(handler)->LostFocus();
		}
		return 1;
	}

	int32_t ScrollView::ScrollBar::Update() {
		auto& g = *GameBase::instance;
		if (g.uiHandler.TryGetPointer() != this) {
			dragging = false;
		}
		else if (!enabled || !visible || !parent || !parent->enabled || !parent->visible || !g.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
			dragging = false;
			SetToUIHandler(false);
		}
		else if (dragging) {
			MousePos2Value();
		}
		UpdateAppearance();
		return 0;
	}

	void ScrollView::InitContentSize(XY const& contentSize_, bool resetPosition_) {
		StopInertia();
		auto& c = children[0];
		assert(c->scissor.pointer() == this);
		if (c->size == contentSize_) return;
		c->size = contentSize_;
		CalcDragLimit(contentSize_);
		if (resetPosition_) {
			c->position = { basePos.x, basePos.y + dragLimit.y };
			c->FillTransRecursive();
		}
		else if (UpdateContentPosition(c->position)) {
			return;
		}
		UpdateScrollBars();
	}

	void ScrollView::CalcDragLimit(XY const& contentSize_) {
		if (size.y > contentSize_.y) {
			basePos = { 0, size.y - contentSize_.y };
		} else {
			basePos = {};
		}
		dragLimit.x = contentSize_.x > size.x ? -(contentSize_.x - size.x) : 0;
		dragLimit.y = contentSize_.y > size.y ? -(contentSize_.y - size.y) : 0;
	}

	bool ScrollView::UpdateContentPosition(XY pos) {
		StopInertia();
		return MoveContent(pos);
	}

	bool ScrollView::MoveContent(XY pos) {
		auto& c = children[0];
		assert(c->scissor.pointer() == this);
		if (pos.x > 0) pos.x = 0;
		else if (pos.x < dragLimit.x) pos.x = dragLimit.x;
		if (pos.y > basePos.y) pos.y = basePos.y;
		else if (pos.y < basePos.y + dragLimit.y) pos.y = basePos.y + dragLimit.y;
		if (pos != c->position) {
			c->position = pos;
			c->FillTransRecursive();
			UpdateScrollBars();
			return true;
		}
		return false;
	}

	void ScrollView::UpdateLayout() {
		if (scrollBarsDirty) UpdateScrollBars();
		for (auto& bar : scrollBars) {
			if (bar) bar->UpdateAppearance();
		}
	}

	void ScrollView::Draw() {
		if (auto bg = background.TryGetPointer(); bg && bg->IsShown()) bg->Draw();
		auto drawContent = [&] {
			FillZNodes(tmpZNodes, children[0], false);
			OrderByZDrawAndClear(tmpZNodes);
			for (auto& bar : scrollBars) {
				if (bar && bar->visible) FillZNodes(tmpZNodes, bar.GetPointer(), false);
			}
			if (!tmpZNodes.Empty()) OrderByZDrawAndClear(tmpZNodes);
		};
		if (scissorEnabled) DirectDrawTo(worldMinXY, worldSize, drawContent);
		else drawContent();
	};

	void ScrollView::OnDescendantDrag(XY origin) {
		OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
		if (GameBase::instance->uiHandler.TryGetPointer() == this) mouseLastPos = mouseDownPos = origin;
	}

	int32_t ScrollView::OnMouseDown(int32_t btnId_) {
		if (!enabled || !visible) return 0;
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT) return 0;
		auto& eb = *GameBase::instance;
		if (auto handler = eb.uiHandler.TryGetPointer(); handler && handler != this) {
			if (eb.mouse[GLFW_MOUSE_BUTTON_LEFT] || !handler->IsBaseOf<InteractionNode>()) return 1;
			// Coasting content can leave its previous button hover one update behind.
			auto interaction = static_cast<InteractionNode*>(handler);
			interaction->pressedInScissor = false;
			interaction->LostFocus();
			if (eb.uiHandler) return 1;
		}
		StopInertia();
		draggingContent = true;
		eb.uiHandler = WeakFromThis(this);
		auto keyboardHandler = eb.GetUIKeyboardHandler();
		if (!keyboardHandler || IsScrollKeyboardHandlerForScrollView(keyboardHandler.pointer)) {
			eb.SetUIKeyboardHandler(WeakFromThis((MouseEventHandlerNode*)this));
		}
		focused = eb.uiKeyboardHandler.TryGetPointer() == this;
		UpdateBackground();
		scrollBarsDirty = true;
		UpdateScrollBars();
		mouseLastPos = mouseDownPos = eb.mousePos;
		return 1;
	}

	int32_t ScrollView::OnKey(int32_t key_, int32_t action_, int32_t) {
		if (action_ == GLFW_RELEASE
			|| GameBase::instance->uiKeyboardHandler.TryGetPointer() != this || !GameBase::instance->IsUIHoverAllowed(this)) return 0;
		auto& content = children[0];
		if (key_ == GLFW_KEY_PAGE_UP) {
			UpdateContentPosition(content->position - XY{ 0.f, size.y });
		}
		else if (key_ == GLFW_KEY_PAGE_DOWN) {
			UpdateContentPosition(content->position + XY{ 0.f, size.y });
		}
		else if (key_ == GLFW_KEY_HOME) {
			UpdateContentPosition({ content->position.x, basePos.y + dragLimit.y });
		}
		else if (key_ == GLFW_KEY_END) {
			UpdateContentPosition({ content->position.x, basePos.y });
		}
		else return 0;
		return 1;
	}

	void ScrollView::OnKeyboardFocusLost() {
		if (!focused) return;
		focused = false;
		UpdateBackground();
		scrollBarsDirty = true;
		UpdateScrollBars();
	}

	int32_t ScrollView::Update() {
		auto self = WeakFromThis(this).Lock();
		if (scrollBarsDirty) UpdateScrollBars();
		auto& eb = *GameBase::instance;
		auto handler = eb.uiHandler.TryGetPointer();
		auto leftDown = bool(eb.mouse[GLFW_MOUSE_BUTTON_LEFT]);
		bool active = true;
		for (Node* node = this; node; node = node->parent.TryGetPointer()) {
			if (!node->enabled || !node->IsShown()) {
				active = false;
				break;
			}
		}
		auto isHovered = active && eb.IsUIScrollViewHoverAllowed(this);
		auto keyboardHandler = eb.GetUIKeyboardHandler();
		if (isHovered && (!keyboardHandler || IsScrollKeyboardHandlerForScrollView(keyboardHandler.pointer))) {
			if (keyboardHandler.pointer != this) {
				eb.SetUIKeyboardHandler(WeakFromThis((MouseEventHandlerNode*)this));
			}
		}
		else if (!isHovered && keyboardHandler.pointer == this) {
			eb.SetUIKeyboardHandler({});
		}
		hovered = isHovered;
		if (GetState() != lastState) {
			UpdateBackground();
			// A callback can change dimensions and opacity. Recursive enablement
			// also changes the flags that drive each bar's independent state.
			UpdateScrollBars();
		}
		if (!active || children.Empty()) {
			StopInertia();
			draggingContent = false;
			if (handler == this && (!active || !leftDown)) SetToUIHandler(false);
			return 0;
		}

		// Ignore stalled frames rather than launching or advancing an old fling.
		auto dt = eb.delta;
		auto validDelta = std::isfinite(dt) && dt > 0.f && dt <= cMaxInertiaFrameDelta;
		if (!validDelta || !inertiaEnabled) StopInertia();
		if (draggingContent && handler != this) {
			StopInertia();
			draggingContent = false;
		}
		if (isHovered) {
			if (leftDown && handler != this) StopInertia();
			bool acceptsWheel = true;
			if (eb.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP] || eb.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN]) {
				Node* root = this;
				while (root->parent) root = root->parent.GetPointer();
				auto overlay = root->FindTopESCHandler();
				// Modal backgrounds also block wheel polling by views behind them.
				if (overlay && overlay->IsBaseOf<Background>() && overlay->enabled && overlay->visible
					&& overlay->z > z) acceptsWheel = false;
			}
			if (acceptsWheel && eb.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP]) {
				UpdateContentPosition(children[0]->position - XY{ 0.f, mouseWheelY });
			}
			else if (acceptsWheel && eb.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN]) {
				UpdateContentPosition(children[0]->position + XY{ 0.f, mouseWheelY });
			}
		}

		if (handler == this) {
			auto before = children[0]->position;
			if (leftDown || eb.mousePos != mouseLastPos) {
				XY movement{};
				if (worldScale.x != 0.f && worldScale.y != 0.f) {
					movement = ToLocalPos(eb.mousePos) - ToLocalPos(mouseLastPos);
				}
				mouseLastPos = eb.mousePos;
				MoveContent(before + movement);
			}
			if (inertiaEnabled && validDelta) RecordDragSample(children[0]->position - before, dt);
			if (leftDown) {
				draggingContent = true;
				return 0;
			}
			draggingContent = false;
			SetToUIHandler(false);
			inertiaVelocity = {};
			if (inertiaEnabled && validDelta && dragSampleDuration > 0.0) {
				XY movement{};
				for (auto const& sample : dragSamples) movement += sample.movement;
				auto average = movement / float(dragSampleDuration);
				inertiaVelocity = { std::clamp(average.x, -cMaxInertiaSpeed, cMaxInertiaSpeed),
					std::clamp(average.y, -cMaxInertiaSpeed, cMaxInertiaSpeed) };
			}
			dragSamples.clear();
			dragSampleDuration = 0.0;
		}

		if (!inertiaEnabled || !validDelta) return 0;
		if (std::abs(inertiaVelocity.x) < cMinInertiaSpeed) inertiaVelocity.x = 0.f;
		if (std::abs(inertiaVelocity.y) < cMinInertiaSpeed) inertiaVelocity.y = 0.f;
		if (!inertiaVelocity.IsZeroSimple()) {
			auto decay = std::exp(-cInertiaDecay * dt);
			MoveContent(children[0]->position + inertiaVelocity * ((1.f - decay) / cInertiaDecay));
			inertiaVelocity *= decay;
			auto pos = children[0]->position;
			if ((inertiaVelocity.x < 0.f && pos.x <= dragLimit.x)
				|| (inertiaVelocity.x > 0.f && pos.x >= 0.f)) inertiaVelocity.x = 0.f;
			if ((inertiaVelocity.y < 0.f && pos.y <= basePos.y + dragLimit.y)
				|| (inertiaVelocity.y > 0.f && pos.y >= basePos.y)) inertiaVelocity.y = 0.f;
		}
		return 0;
	}

}
