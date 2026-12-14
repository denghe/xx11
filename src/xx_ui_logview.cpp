#include "xx_ui_logview.h"
#include "xx_ui_scrollview.h"
#include "xx_ui_background.h"
#include "xx_ui_button.h"
#include "xx_gamebase.h"
#include "xx_glfw.h"

namespace xx {

	static bool IsScrollKeyboardHandlerForLogView(MouseEventHandlerNode const* handler) {
		return handler && (handler->IsBaseOf<ScrollView>() || handler->IsBaseOf<ScrollBarBase>() || handler->IsBaseOf<LogView>());
	}

	LogView& LogView::Init(int64_t z_, XY position_, XY anchor_, XY scale_, XY size_, int32_t maxLogs_,
		ScrollViewDefaults const& defaults_) {
		assert(maxLogs_ > 0 && size_.x >= 0 && size_.y >= 0);
		auto self = WeakFromThis(this).Lock();
		auto before = revision;
		ClearLogs();
		if (revision != before + 1) return *this;
		SetToUIHandler(false);
		RetireChrome();
		dragging = false;
		StopInertia();
		if (GameBase::instance->uiKeyboardHandler.TryGetPointer() == this) {
			GameBase::instance->SetUIKeyboardHandler({});
		}
		focused = false;
		hovered = false;
		children.Clear();
		maxLogs = std::max(1, maxLogs_);
		viewportHeight = size_.y;
		Node::InitDerived<LogView>(z_, position_, anchor_, scale_, size_);
		auto content = Make<Node>();
		content->scissor = WeakFromThis(this);
		content->Init(z, {}, {}, 1, size);
		auto background = Make<Scale9>();
		background->scissor = WeakFromThis(this);
		background->inParentArea = false;
		auto bar = Make<ScrollBar>();
		bar->scissor = WeakFromThis(this);
		bar->vertical = true;
		bar->Make<Scale9>();
		bar->Make<Scale9>();
		if (!bmf) bmf = GameBase::instance->uiDefaults.font;
		SetDefaults(defaults_);
		TryRegisterAutoUpdate();
		TryRegisterLayoutUpdate();
		return *this;
	}

	LogView::~LogView() {
		DetachVisible();
		SetToUIHandler(false);
		RetireChrome();
	}

	void LogView::RetireChrome() {
		for (auto& node : children) {
			node->parent.Reset();
			node->indexAtParentChildren = -1;
			node->visible = node->enabled = false;
			if (!node->IsBaseOf<MouseEventHandlerNode>()) continue;
			auto handler = static_cast<MouseEventHandlerNode*>(node.pointer);
			handler->SetToUIHandler(false);
			handler->pressedInScissor = false;
			if (handler->indexAtUiGrid != -1) {
				GameBase::instance->uiGrid.Remove(handler->indexAtUiGrid);
				handler->indexAtUiGrid = -1;
			}
		}
		if (children.len >= 3) RefScrollBar().dragging = false;
	}

	void LogView::StopInertia() {
		inertiaVelocity = 0.f;
		dragSamples.clear();
		dragSampleDuration = 0.0;
	}

	void LogView::RecordDragSample(double movement, float duration) {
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
				oldest.movement *= (oldest.duration - excess) / oldest.duration;
				oldest.duration -= excess;
				dragSampleDuration = cDragSampleWindow;
			}
		}
	}

	double LogView::GetContentHeight() const {
		return logs.Empty() ? 0.0 : logs[logs.Count() - 1].bottom - logs[0].top;
	}

	double LogView::GetMaxScrollOffset() const {
		return std::max(0.0, GetContentHeight() - std::max(0.f, size.y));
	}

	bool LogView::AtEnd() const {
		return scrollOffset >= GetMaxScrollOffset() - 0.001;
	}

	float LogView::GetScrollBarWidth() const {
		auto width = scrollBarWidth < 0.f ? barWidth : scrollBarWidth;
		if (scrollBarWidth < 0.f && width <= 0.f) width = 12.f;
		return std::clamp(width, 0.f, std::max(0.f, size.x));
	}

	float LogView::GetContentWidth() const {
		// Reserve the bar's strip even before overflow, keeping appended text widths stable.
		return std::max(0.f, size.x - (scrollBarEnabled ? GetScrollBarWidth() : 0.f));
	}

	LogView& LogView::AppendNode(Shared<Node> node_, float height_) {
		assert(children.len >= 3 && node_ && !node_->parent);
		assert(node_.pointer != this && node_->scale.x >= 0 && node_->scale.y >= 0);
		auto height = std::max({ 1.f, height_, node_->GetScaledSize().y });
		assert(std::isfinite(height));
		auto follow = autoScroll && AtEnd();
		auto top = logs.Empty() ? 0.0 : logs[logs.Count() - 1].bottom;
		auto self = WeakFromThis(this).Lock();
		Invalidate();
		auto before = revision;
		auto& entry = logs.Emplace();
		entry.node = std::move(node_);
		entry.top = top;
		entry.bottom = top + height;
		Suspend(entry);
		if (revision != before || !Trim()) return *this;
		if (follow) scrollOffset = GetMaxScrollOffset();
		return *this;
	}

	bool LogView::Trim() {
		if (logs.Empty()) return true;
		auto oldTop = logs[0].top;
		while (logs.Count() > maxLogs) {
			auto& entry = logs[0];
			auto node = entry.node;
			Invalidate();
			auto before = revision;
			if (node->parent) {
				Suspend(entry);
				if (revision != before) return false;
				node->parent.Reset();
				node->indexAtParentChildren = -1;
			}
			logs.Pop();
			++firstLogId;
		}
		scrollOffset = std::clamp(scrollOffset - (logs[0].top - oldTop), 0.0, GetMaxScrollOffset());
		return true;
	}

	void LogView::Suspend(Entry& entry_) {
		auto& g = *GameBase::instance;
		auto root = entry_.node;
		auto belongs = [root](Node* node) {
			for (; node; node = node->parent.TryGetPointer()) if (node == root.pointer) return true;
			return false;
		};
		// Leave null slots rather than erasing: a LogView may synchronize while
		// GameBase is iterating this registry. TryRegisterAutoUpdate reuses them.
		for (auto& update : g.uiAutoUpdates) {
			if (auto node = update.TryGetPointer(); node && belongs(node)) {
				entry_.suspendedUpdates.Emplace(update);
				update.Reset();
			}
		}
		for (auto& layout : g.uiLayoutUpdates) {
			if (auto node = layout.TryGetPointer(); node && belongs(node)) {
				entry_.suspendedLayouts.Emplace(layout);
				layout.Reset();
			}
		}
		auto removeInput = [&](auto&& self, Node* node) -> void {
			node->focused = false;
			if (node->IsBaseOf<MouseEventHandlerNode>()) {
				auto handler = static_cast<MouseEventHandlerNode*>(node);
				handler->SetToUIHandler(false);
				handler->pressedInScissor = false;
				if (handler->indexAtUiGrid != -1) {
					g.uiGrid.Remove(handler->indexAtUiGrid);
					handler->indexAtUiGrid = -1;
				}
			}
			for (auto& child : node->children) self(self, child.pointer);
		};
		removeInput(removeInput, root.pointer);
		// Focus loss may call user code that clears or reinitializes this view.
		// Do not access entry_ after publishing the focus change.
		if (auto keyboard = g.uiKeyboardHandler.TryGetPointer(); keyboard && belongs(keyboard)) {
			g.SetUIKeyboardHandler({});
			removeInput(removeInput, root.pointer);
		}
	}

	void LogView::Resume(Entry& entry_) {
		for (auto& node : entry_.suspendedUpdates) {
			if (node) node->TryRegisterAutoUpdate();
		}
		entry_.suspendedUpdates.Clear();
		for (auto& node : entry_.suspendedLayouts) {
			if (node) node->TryRegisterLayoutUpdate();
		}
		entry_.suspendedLayouts.Clear();
	}

	bool LogView::DetachVisible() {
		if (children.Empty()) return true;
		auto content = children[0];
		auto detached = std::move(content->children);
		auto attached = firstAttachedId;
		auto before = revision;
		for (int32_t i = 0; i < detached.len; ++i) {
			auto id = attached + i;
			auto node = detached[i];
			node->parent.Reset();
			node->indexAtParentChildren = -1;
			if (revision == before && id >= firstLogId && id - firstLogId < uint64_t(logs.Count())) {
				Suspend(logs[int32_t(id - firstLogId)]);
			}
			else {
				Entry retired;
				retired.node = std::move(node);
				Suspend(retired);
			}
		}
		return revision == before;
	}

	void LogView::ClearLogs() {
		auto self = WeakFromThis(this).Lock();
		StopInertia();
		Invalidate();
		if (!DetachVisible()) return;
		logs.Clear();
		firstLogId = firstAttachedId = 0;
		scrollOffset = 0;
	}

	LogView& LogView::SetFont(Shared<BMFont> font_) {
		assert(font_);
		bmf = std::move(font_);
		return *this;
	}

	LogView& LogView::Image(Frame frame_, XY fixedSize_, bool keepAspect_, ImageRadians radians_, RGBA8 color_, float colorplus_) {
		auto node = MakeShared<::xx::Image>();
		node->typeId = ::xx::Image::cTypeId;
		node->Init(z, {}, { 0, 1 }, std::move(frame_), fixedSize_, keepAspect_, radians_, color_, colorplus_);
		return Append(std::move(node));
	}

	LogView& LogView::SetMaxLogs(int32_t maxLogs_) {
		assert(maxLogs_ > 0);
		auto follow = autoScroll && AtEnd();
		auto self = WeakFromThis(this).Lock();
		Invalidate();
		maxLogs = std::max(1, maxLogs_);
		if (!Trim()) return *this;
		if (follow) scrollOffset = GetMaxScrollOffset();
		return *this;
	}

	LogView& LogView::SetAutoScroll(bool enabled_) {
		autoScroll = enabled_;
		return *this;
	}

	LogView& LogView::SetOverscan(float distance_) {
		overscan = std::max(0.f, distance_);
		Invalidate();
		return *this;
	}

	LogView& LogView::SetMouseWheelSpeed(float multiplier_) {
		mouseWheelSpeed = cMouseWheelBaseSpeed * std::max(0.f, multiplier_);
		return *this;
	}

	LogView& LogView::SetInertiaEnabled(bool enabled_) {
		inertiaEnabled = enabled_;
		if (!enabled_) StopInertia();
		return *this;
	}

	LogView& LogView::SetVerticalScrollBarEnabled(bool enabled_, float width_) {
		scrollBarEnabled = enabled_;
		if (width_ >= 0.f) scrollBarWidth = width_;
		Invalidate();
		Refresh();
		return *this;
	}

	LogView& LogView::SetVerticalScrollBarAlpha(float alpha_) {
		scrollBarAlpha = std::clamp(alpha_, 0.f, 1.f);
		Invalidate();
		Refresh();
		return *this;
	}

	LogView& LogView::ScrollTo(double offset_) {
		if (!std::isfinite(offset_)) return *this;
		StopInertia();
		auto next = std::clamp(offset_, 0.0, GetMaxScrollOffset());
		if (next != scrollOffset) {
			scrollOffset = next;
			Invalidate();
		}
		Refresh();
		return *this;
	}

	LogView& LogView::ScrollBy(double distance_) {
		return ScrollTo(scrollOffset + distance_);
	}

	LogView& LogView::SetDefaults(ScrollViewDefaults const& cfg) {
		assert(children.len >= 3);
		backgroundPaddings = cfg.backgroundPaddings;
		RefBackground().Set(cfg.background, cfg.colorplus);
		barWidth = cfg.scrollBarWidth;
		barAlpha = cfg.scrollBarVerticalAlpha;
		RefScrollBar().SetDefaults(cfg);
		onStateChanged = cfg.onLogStateChanged;
		lastState = UIState::Unknown;
		Invalidate();
		Refresh();
		return *this;
	}

	void LogView::TransUpdate() {
		MouseEventHandlerNode::TransUpdate();
		auto wasAtEnd = scrollOffset >= std::max(0.0, GetContentHeight() - viewportHeight) - 0.001;
		viewportHeight = std::max(0.f, size.y);
		if (autoScroll && wasAtEnd) scrollOffset = GetMaxScrollOffset();
		Invalidate();
		Refresh();
	}

	void LogView::Refresh() {
		if (!dirty || refreshing || children.len < 3) return;
		auto self = WeakFromThis(this).Lock();
		refreshing = true;
		auto before = revision;
		auto guard = MakeScopeGuard([&] {
			refreshing = false;
			if (revision != before) dirty = true;
		});
		// A state callback may change the reserved scrollbar width.
		ApplyUIState(*this, lastState, GetState());
		if (revision != before) return;
		scrollOffset = std::clamp(scrollOffset, 0.0, GetMaxScrollOffset());
		auto content = children[0];
		content->size = { GetContentWidth(), std::max(0.f, size.y) };
		content->FillTrans();
		if (revision != before) return;
		wasActive = IsActive();
		if (!wasActive) {
			// Keep the same window while an ancestor hides/disables it, so callers
			// that snapshot and restore recursive state retain those exact nodes.
			for (int32_t i = 0; i < content->children.len; ++i) {
				auto id = firstAttachedId + i;
				if (id >= firstLogId && id - firstLogId < uint64_t(logs.Count())) Suspend(logs[int32_t(id - firstLogId)]);
				if (revision != before) return;
			}
			UpdateAppearance();
			dirty = false;
			return;
		}
		auto count = logs.Count();
		int32_t begin{}, end{};
		if (count && size.x > 0 && size.y > 0) {
			auto top = logs[0].top + scrollOffset - overscan;
			auto bottom = logs[0].top + scrollOffset + size.y + overscan;
			// Queue random access remains O(1), including across the ring boundary.
			int32_t lo = 0, hi = count;
			while (lo < hi) {
				auto mid = lo + (hi - lo) / 2;
				if (logs[mid].bottom <= top) lo = mid + 1;
				else hi = mid;
			}
			begin = lo;
			hi = count;
			while (lo < hi) {
				auto mid = lo + (hi - lo) / 2;
				if (logs[mid].top < bottom) lo = mid + 1;
				else hi = mid;
			}
			end = lo;
		}
		auto first = firstLogId + begin;
		auto last = firstLogId + end;
		for (int32_t i = 0; i < content->children.len; ++i) {
			auto id = firstAttachedId + i;
			if (id >= first && id < last) continue;
			if (id >= firstLogId && id - firstLogId < uint64_t(count)) Suspend(logs[int32_t(id - firstLogId)]);
			if (revision != before) return;
			content->children[i]->parent.Reset();
			content->children[i]->indexAtParentChildren = -1;
		}
		auto oldChildren = std::move(content->children);
		oldChildren.Clear();
		if (revision != before) return;
		content->children = std::move(oldChildren);
		firstAttachedId = first;
		auto origin = count ? logs[0].top + scrollOffset : 0.0;
		for (auto i = begin; i < end; ++i) {
			auto& entry = logs[i];
			auto node = entry.node;
			if (!node->parent) {
				node->parent = WeakFromThis(content.pointer);
				node->SetScissorRecursive(WeakFromThis(this));
				node->inParentArea = true;
			}
			node->indexAtParentChildren = content->children.len;
			content->children.Emplace(node);
			node->anchor = { 0, 1 };
			// Subtract in double before converting to local float coordinates.
			node->position = { 0, size.y - float(entry.top - origin) };
			Resume(entry);
		}
		// Publish a complete window before virtual transform callbacks can mutate it.
		for (auto i = begin; i < end; ++i) {
			auto node = logs[i].node;
			node->FillTransRecursive();
			if (revision != before) return;
		}
		UpdateAppearance();
		dirty = false;
	}

	void LogView::UpdateAppearance() {
		auto& background = RefBackground();
		background.size = size + backgroundPaddings.Total();
		background.position = anchor * background.size - backgroundPaddings.LeftBottom();
		background.anchor = anchor;
		background.visible = visible;
		background.enabled = enabled;
		background.alpha = alpha;
		background.z = z == std::numeric_limits<int64_t>::min() ? z : z - 1;
		background.FillTrans();

		auto& bar = RefScrollBar();
		auto width = GetScrollBarWidth();
		auto shown = scrollBarEnabled && width > 0 && size.y > 0 && GetMaxScrollOffset() > 0;
		bar.visible = visible && shown;
		bar.enabled = IsActive() && shown;
		bar.SetAlphaRecursive(alpha * std::clamp(scrollBarAlpha < 0.f ? barAlpha : scrollBarAlpha, 0.f, 1.f));
		if (!bar.enabled) {
			bar.dragging = false;
			bar.SetToUIHandler(false);
		}
		// Inspect the attached window only, regardless of total history length.
		auto barZ = z;
		auto maxZ = [&](auto&& self, Node* node) -> void {
			barZ = std::max(barZ, node->z);
			for (auto& child : node->children) self(self, child.pointer);
		};
		maxZ(maxZ, &RefContent());
		if (barZ < std::numeric_limits<int64_t>::max()) ++barZ;
		bar.z = barZ;
		bar.position = { size.x - width, 0 };
		bar.anchor = {};
		bar.size = bar.visible ? XY{ width, size.y } : XY{};
		bar.FillTrans();
		bar.thumbLength = shown ? std::clamp(float(size.y * size.y / GetContentHeight()),
			std::min(width * 2.f, size.y * 0.5f), size.y) : 0.f;
		bar.thumbOffset = shown ? float((size.y - bar.thumbLength) * (1.0 - scrollOffset / GetMaxScrollOffset())) : 0.f;
		bar.LayoutParts();
		bar.UpdateAppearance(true);
	}

	void LogView::ScrollBar::UpdateAppearance(bool force) {
		if (children.len < 2 || !parent) return;
		auto view = static_cast<LogView*>(parent.GetPointer());
		focused = enabled && visible && view->IsActive() && (MousePosInArea() || dragging);
		RefreshParts(force);
	}

	void LogView::ScrollBar::MousePos2Value() {
		if (!parent || worldScale.y == 0 || size.y <= thumbLength) return;
		auto view = parent.Lock().As<LogView>();
		auto local = ToLocalPos(GameBase::instance->mousePos);
		auto value = std::clamp((local.y - dragOffset) / (size.y - thumbLength), 0.f, 1.f);
		view->ScrollTo((1.0 - value) * view->GetMaxScrollOffset());
	}

	int32_t LogView::ScrollBar::OnMouseDown(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || !enabled || !visible || !parent || !MousePosInArea()) return 0;
		auto self = WeakFromThis(this).Lock();
		auto view = parent.Lock().As<LogView>();
		if (!view->IsActive()) return 0;
		auto before = view->revision;
		auto& g = *GameBase::instance;
		if (auto handler = g.uiHandler.Lock(); handler && handler.pointer != this) {
			if (g.mouse[GLFW_MOUSE_BUTTON_LEFT]) return 1;
			static_cast<MouseEventHandlerNode*>(handler.pointer)->pressedInScissor = false;
			if (handler->IsBaseOf<InteractionNode>()) static_cast<InteractionNode*>(handler.pointer)->LostFocus();
			if (view->revision != before) return 1;
		}
		auto local = ToLocalPos(g.mousePos);
		dragOffset = local.y >= thumbOffset && local.y <= thumbOffset + thumbLength
			? local.y - thumbOffset : thumbLength * 0.5f;
		dragging = true;
		SetToUIHandler(true);
		MousePos2Value();
		UpdateAppearance();
		return 1;
	}

	int32_t LogView::ScrollBar::OnMouseMove() {
		if (!enabled || !visible) return 0;
		UpdateAppearance();
		return 1;
	}

	bool LogView::IsActive() const {
		for (Node const* node = this; node; node = node->parent.TryGetPointer()) {
			if (!node->IsShown() || !node->enabled) return false;
		}
		return true;
	}

	bool LogView::AcceptsWheel() const {
		if (!GameBase::instance->IsUIHoverAllowed(this)) return false;
		Node const* root = this;
		while (root->parent) root = root->parent.GetPointer();
		auto overlay = const_cast<Node*>(root)->FindTopESCHandler();
		return !overlay || !overlay->IsBaseOf<Background>() || !overlay->visible || !overlay->enabled || overlay->z <= z;
	}

	void LogView::OnDescendantDrag(XY origin) {
		OnMouseDown(GLFW_MOUSE_BUTTON_LEFT);
		if (GameBase::instance->uiHandler.TryGetPointer() == this) mouseLastPos = origin;
	}

	int32_t LogView::OnMouseDown(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || !IsActive()) return 0;
		auto self = WeakFromThis(this).Lock();
		auto before = revision;
		auto& g = *GameBase::instance;
		if (auto handler = g.uiHandler.Lock(); handler && handler.pointer != this) {
			if (g.mouse[GLFW_MOUSE_BUTTON_LEFT] || !handler->IsBaseOf<InteractionNode>()) return 1;
			static_cast<MouseEventHandlerNode*>(handler.pointer)->pressedInScissor = false;
			static_cast<InteractionNode*>(handler.pointer)->LostFocus();
			if (revision != before) return 1;
			if (g.uiHandler) return 1;
		}
		dragging = true;
		StopInertia();
		mouseLastPos = g.mousePos;
		SetToUIHandler(true);
		auto keyboardHandler = g.GetUIKeyboardHandler();
		if (!keyboardHandler || IsScrollKeyboardHandlerForLogView(keyboardHandler.pointer)) {
			g.SetUIKeyboardHandler(WeakFromThis((MouseEventHandlerNode*)this));
		}
		focused = g.uiKeyboardHandler.TryGetPointer() == this;
		Invalidate();
		Refresh();
		return 1;
	}

	int32_t LogView::OnKey(int32_t key_, int32_t action_, int32_t) {
		if (action_ == GLFW_RELEASE
			|| GameBase::instance->uiKeyboardHandler.TryGetPointer() != this || !GameBase::instance->IsUIHoverAllowed(this)) return 0;
		if (key_ == GLFW_KEY_PAGE_UP) ScrollBy(-size.y);
		else if (key_ == GLFW_KEY_PAGE_DOWN) ScrollBy(size.y);
		else if (key_ == GLFW_KEY_HOME) ScrollToTop();
		else if (key_ == GLFW_KEY_END) ScrollToEnd();
		else return 0;
		return 1;
	}

	void LogView::OnKeyboardFocusLost() {
		if (!focused) return;
		focused = false;
		Invalidate();
		Refresh();
	}

	int32_t LogView::Update() {
		auto self = WeakFromThis(this).Lock();
		auto active = IsActive();
		auto& g = *GameBase::instance;
		auto isHovered = active && g.IsUIHoverAllowed(this);
		auto keyboardHandler = g.GetUIKeyboardHandler();
		if (isHovered && (!keyboardHandler || IsScrollKeyboardHandlerForLogView(keyboardHandler.pointer))) {
			if (keyboardHandler.pointer != this) {
				g.SetUIKeyboardHandler(WeakFromThis((MouseEventHandlerNode*)this));
			}
		}
		else if (!isHovered && keyboardHandler.pointer == this) {
			g.SetUIKeyboardHandler({});
		}
		hovered = isHovered;
		if (GetState() != lastState) Invalidate();
		if (!active || active != wasActive) Invalidate();
		Refresh();
		if (dirty || children.len < 3) return 0;
		auto heldBar = children[2].As<ScrollBar>();
		auto& bar = *heldBar;
		auto leftDown = bool(g.mouse[GLFW_MOUSE_BUTTON_LEFT]);
		if (!active) {
			dragging = bar.dragging = false;
			StopInertia();
			SetToUIHandler(false);
			bar.SetToUIHandler(false);
			bar.UpdateAppearance();
			return 0;
		}
		auto handler = g.uiHandler.TryGetPointer();
		auto dt = g.delta;
		auto validDelta = std::isfinite(dt) && dt > 0.f && dt <= cMaxInertiaFrameDelta;
		if (!validDelta || !inertiaEnabled) StopInertia();
		if (dragging && handler != this) {
			StopInertia();
			dragging = false;
		}
		if (bar.dragging && handler == &bar) {
			if (leftDown) bar.MousePos2Value();
			else {
				bar.dragging = false;
				bar.SetToUIHandler(false);
			}
		}
		else bar.dragging = false;
		if (dragging && handler == this) {
			auto before = scrollOffset;
			if (worldScale.y != 0 && g.mousePos != mouseLastPos) {
				auto movement = (g.mousePos.y - mouseLastPos.y) / worldScale.y;
				auto next = std::clamp(scrollOffset + movement, 0.0, GetMaxScrollOffset());
				if (next != scrollOffset) {
					scrollOffset = next;
					Invalidate();
					Refresh();
				}
			}
			mouseLastPos = g.mousePos;
			if (inertiaEnabled && validDelta) RecordDragSample(scrollOffset - before, dt);
			if (!leftDown) {
				dragging = false;
				SetToUIHandler(false);
				inertiaVelocity = 0.f;
				if (inertiaEnabled && validDelta && dragSampleDuration > 0.0) {
					double movement{};
					for (auto const& sample : dragSamples) movement += sample.movement;
					inertiaVelocity = std::clamp(float(movement / dragSampleDuration), -cMaxInertiaSpeed, cMaxInertiaSpeed);
				}
				dragSamples.clear();
				dragSampleDuration = 0.0;
			}
		}
		else dragging = false;
		if (!leftDown && MousePosInArea() && AcceptsWheel()) {
			if (g.mouse[GLFW_MOUSE_BUTTON_WHEEL_UP]) ScrollBy(-mouseWheelSpeed);
			else if (g.mouse[GLFW_MOUSE_BUTTON_WHEEL_DOWN]) ScrollBy(mouseWheelSpeed);
		}
		if (inertiaEnabled && validDelta) {
			if (std::abs(inertiaVelocity) < cMinInertiaSpeed) inertiaVelocity = 0.f;
			if (inertiaVelocity != 0.f) {
				auto decay = std::exp(-cInertiaDecay * dt);
				auto next = std::clamp(scrollOffset + inertiaVelocity * ((1.f - decay) / cInertiaDecay), 0.0, GetMaxScrollOffset());
				if (next != scrollOffset) {
					scrollOffset = next;
					Invalidate();
					Refresh();
				}
				inertiaVelocity *= decay;
				if ((inertiaVelocity < 0.f && scrollOffset <= 0.0)
					|| (inertiaVelocity > 0.f && scrollOffset >= GetMaxScrollOffset())) inertiaVelocity = 0.f;
			}
		}
		bar.UpdateAppearance();
		return 0;
	}

	void LogView::UpdateLayout() {
		auto self = WeakFromThis(this).Lock();
		if (IsActive() != wasActive) Invalidate();
		Refresh();
	}

	void LogView::Draw() {
		auto self = WeakFromThis(this).Lock();
		if (dirty || children.len < 3) return;
		if (RefBackground().IsShown()) RefBackground().Draw();
		DirectDrawTo(worldMinXY, worldSize, [&] {
			FillZNodes(tmpZNodes, &RefContent(), false);
			OrderByZDrawAndClear(tmpZNodes);
			if (RefScrollBar().IsShown()) {
				FillZNodes(tmpZNodes, &RefScrollBar(), false);
				OrderByZDrawAndClear(tmpZNodes);
			}
		});
	}
}
