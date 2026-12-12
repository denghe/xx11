#include "xx_ui_window.h"
#include "xx_gamebase.h"
#include "xx_string.h"

namespace xx {
    namespace {
        void UIWindowRect(XY pos, XY size, RGBA8 color, float alpha, float radians = 0.f, XY anchor = {}) {
            auto& g = *GameBase::instance;
            auto& frame = g.uiTextInputRect;
            if (!frame.tex || size.x <= 0 || size.y <= 0) return;
            color.a = uint8_t(color.a * std::clamp(alpha, 0.f, 1.f));
            g.Quad().Draw(*frame.tex, frame.uvRect, pos, anchor,
                size / XY{ float(frame.uvRect.w), float(frame.uvRect.h) }, radians, 1.f, color);
        }
        void UIWindowZRange(Node& node, int32_t& min, int32_t& max) {
            min = std::min(min, node.z);
            max = std::max(max, node.z);
            for (auto& c : node.children) UIWindowZRange(*c, min, max);
        }
        void UIWindowShiftZ(Node& node, int32_t delta) {
            node.z += delta;
            for (auto& c : node.children) UIWindowShiftZ(*c, delta);
        }
    }

    UIWindow& UIWindow::Init(int32_t z_, XY position_, XY anchor_, XY size_, std::string_view title_) {
        assert(children.Empty());
        z = z_;
        position = position_;
        anchor = anchor_;
        size = size_;
        title = title_;
        escHandler = true;
        FillTrans();
        auto label = Make<Label>();
        label->SetSkin(skin);
        label->Init(z + 3, {}, { 0, .5f }, skin->window.fontSize, skin->window.textColor, 1.f, skin->font);
        auto content = Make<ScrollView>();
        auto contentSkin = MakeShared<Skin>(*skin);
        for (auto* cfg : { &contentSkin->scrollView.normal, &contentSkin->scrollView.highlight, &contentSkin->scrollView.dark }) {
            cfg->background = {};
            cfg->backgroundPaddings = {};
        }
        content->SetSkin(contentSkin);
        content->Init(z + 1, {}, {}, 1, { 1, 1 }, { 1, 1 });
        content->SetInertiaEnabled(false);
        for (int32_t i = 0; i < 3; ++i) {
            auto button = Make<ChromeButton>();
            button->SetSkin(skin);
            button->action = i;
            button->Init(z + 4, {}, {}, { skin->window.buttonWidth, skin->window.titleHeight });
            auto weak = WeakFromThis(this);
            button->onClicked = [weak, i] {
                if (auto w = weak.Lock()) {
                    if (i == 0) w->IsMinimized() ? w->Restore() : w->Minimize();
                    else if (i == 1) w->IsMaximized() ? w->Restore() : w->Maximize();
                    else w->Close();
                }
            };
        }
        initialized = true;
        SaveNormalBounds();
        RefreshLayout();
        return *this;
    }

    void UIWindow::SetSkin(Shared<Skin> skin_) {
        Node::SetSkin(std::move(skin_));
        if (!initialized) return;
        RefTitle().SetSkin(skin);
        for (int32_t i = 2; i < 5; ++i) children[i]->SetSkin(skin);
        auto contentSkin = MakeShared<Skin>(*skin);
        for (auto* cfg : { &contentSkin->scrollView.normal, &contentSkin->scrollView.highlight, &contentSkin->scrollView.dark }) {
            cfg->background = {};
            cfg->backgroundPaddings = {};
        }
        RefContent().SetSkin(contentSkin);
        RefreshLayout();
    }

    UIWindow& UIWindow::SetTitle(std::string_view title_) {
        title = title_;
        RefreshLayout();
        return *this;
    }

    void UIWindow::SaveNormalBounds() {
        normalPosition = position;
        normalAnchor = anchor;
        normalSize = size;
    }

    void UIWindow::ApplyLayout() {
        if (!initialized) return;
        auto& cfg = skin->window;
        auto height = std::max(24.f, cfg.titleHeight);
        auto width = std::max(24.f, cfg.buttonWidth);
        if (state == State::Maximized) {
            auto& g = *GameBase::instance;
            auto min = parent ? parent->ToLocalPos(g.worldMinXY) : g.worldMinXY;
            auto max = parent ? parent->ToLocalPos(g.worldMaxXY) : g.worldMaxXY;
            size = (max - min) / scale;
            position = min + size * scale * anchor;
        }
        else {
            size.x = std::max(size.x, width * 3 + 100.f);
            size.y = state == State::Minimized ? height : std::max(size.y, height + 60.f);
        }
        auto border = std::max(0.f, cfg.borderWidth);
        auto& content = RefContent();
        content.visible = state != State::Minimized;
        content.position = { border, border };
        auto oldViewport = content.size;
        auto fitContent = content.children[0]->size == oldViewport;
        if (state != State::Minimized)
            content.size = { std::max(1.f, size.x - border * 2), std::max(1.f, size.y - height - border) };
        content.z = z + 1;
        // Keep user controls and their individual visibility / enabled states intact.
        if (content.size != oldViewport) {
            if (fitContent) content.InitContentSize(content.size);
            else {
                content.CalcDragLimit(content.children[0]->size);
                content.UpdateContentPosition(content.children[0]->position);
            }
        }
        auto& label = RefTitle();
        label.Init(z + 3, { 14.f, size.y - height * .5f }, { 0, .5f },
            std::max(1.f, cfg.fontSize), cfg.textColor, 1.f, skin->font);
        auto text = StringU8ToU32(title);
        auto available = std::max(0.f, size.x - width * 3 - 28.f);
        auto count = Label::Calc(cfg.fontSize, available, text, skin->font).len;
        label.SetText(std::u32string_view(text).substr(0, count));
        for (int32_t i = 0; i < 3; ++i) {
            auto& button = At<ChromeButton>(2 + i);
            button.position = { size.x - border - width * (3 - i), size.y - height };
            button.size = { width, height - border };
            button.z = z + 4;
        }
        RefMinimizeButton().enabled = !modal;
    }

    void UIWindow::TransUpdate() {
        MouseEventHandlerNode::TransUpdate();
        if (initialized && lastContentSize != RefContent().size) {
            lastContentSize = RefContent().size;
            onResized();
        }
    }

    void UIWindow::RefreshLayout() { FillTransRecursive(); }

    void UIWindow::BringToFront() {
        if (!parent || !GameBase::instance->IsUIInputAllowed(this)) return;
        std::vector<UIWindow*> windows;
        for (auto& child : parent->children) {
            if (child->IsBaseOf<UIWindow>()) windows.push_back(static_cast<UIWindow*>(child.pointer));
        }
        std::sort(windows.begin(), windows.end(), [](auto a, auto b) { return a->z < b->z; });
        auto it = std::find(windows.begin(), windows.end(), this);
        if (it == windows.end()) return;
        windows.erase(it);
        windows.push_back(this);
        int32_t next = std::numeric_limits<int32_t>::max();
        for (auto window : windows) next = std::min(next, window->z);
        for (auto window : windows) {
            auto min = window->z, max = window->z;
            UIWindowZRange(*window, min, max);
            auto delta = next - min;
            UIWindowShiftZ(*window, delta);
            next = max + delta + 16;
            window->FillTransRecursive();
        }
    }

    void UIWindow::ReleaseInput() {
        auto& g = *GameBase::instance;
        if (Owns(g.uiKeyboardHandler.TryGetPointer())) g.SetUIKeyboardHandler({});
        if (auto handler = g.uiHandler.Lock(); Owns(handler.pointer)) {
            if (handler->IsBaseOf<InteractionNode>()) static_cast<InteractionNode*>(handler.pointer)->LostFocus();
            g.uiHandler.Reset();
        }
        dragging = false;
    }

    void UIWindow::Minimize() {
        if (modal || IsMinimized()) return;
        ReleaseInput();
        beforeMinimize = state;
        if (state == State::Normal) SaveNormalBounds();
        // The title bar stays at the same world position.
        position.y += (size.y - skin->window.titleHeight) * scale.y * (1.f - anchor.y);
        state = State::Minimized;
        RefreshLayout();
        BringToFront();
    }

    void UIWindow::Maximize() {
        if (IsMaximized()) return;
        ReleaseInput();
        if (state == State::Normal) SaveNormalBounds();
        state = State::Maximized;
        BringToFront();
        RefreshLayout();
    }

    void UIWindow::Restore() {
        if (state == State::Normal) return;
        ReleaseInput();
        state = IsMinimized() ? beforeMinimize : State::Normal;
        if (state == State::Normal) {
            position = normalPosition;
            anchor = normalAnchor;
            size = normalSize;
        }
        RefreshLayout();
        BringToFront();
    }

    UIWindow& UIWindow::SetModal(bool modal_) {
        if (modal == modal_) return *this;
        auto& g = *GameBase::instance;
        modal = modal_;
        if (modal) {
            // Raise before installing the input scope, then take keyboard / drag capture.
            BringToFront();
            g.PushUIModal(WeakFromThis((Node*)this));
            Maximize();
            BringToFront();
        }
        else g.RemoveUIModal(this);
        RefreshLayout();
        return *this;
    }

    void UIWindow::Close() {
        if (closed) return;
        closed = true;
        auto keepAlive = WeakFromThis(this).Lock();
        ReleaseInput();
        if (modal) {
            modal = false;
            GameBase::instance->RemoveUIModal(this);
        }
        visible = false;
        escHandler = false;
        if (parent) SwapRemove();
        onClosed();
    }

    void UIWindow::OnDescendantMouseDown() { BringToFront(); }

    int32_t UIWindow::OnMouseDown(int32_t btnId_) {
        if (!enabled || !visible) return 0;
        BringToFront();
        if (btnId_ == GLFW_MOUSE_BUTTON_LEFT && state != State::Maximized && !modal) {
            auto& g = *GameBase::instance;
            if (ToLocalPos(g.mousePos).y >= size.y - skin->window.titleHeight) {
                if (auto h = g.uiHandler.Lock(); h && h->IsBaseOf<InteractionNode>())
                    static_cast<InteractionNode*>(h.pointer)->LostFocus();
                dragging = true;
                dragMouse = ToParentLocalPos(g.mousePos);
                dragPosition = position;
                SetToUIHandler(true);
                TryRegisterAutoUpdate();
            }
        }
        return 1;
    }

    int32_t UIWindow::OnMouseMove() { return 1; }

    int32_t UIWindow::OnMouseUp(int32_t btnId_) {
        if (btnId_ == GLFW_MOUSE_BUTTON_LEFT && dragging) {
            // Apply the final pointer position even if there was no intervening update.
            auto nextPosition = dragPosition + ToParentLocalPos(GameBase::instance->mousePos) - dragMouse;
            if (IsMinimized()) normalPosition += nextPosition - position;
            position = nextPosition;
            dragging = false;
            SetToUIHandler(false);
            RefreshLayout();
        }
        return 1;
    }

    int32_t UIWindow::Update() {
        if (!dragging) return 1;
        auto& g = *GameBase::instance;
        if (!g.mouse[GLFW_MOUSE_BUTTON_LEFT] || g.uiHandler.TryGetPointer() != this) {
            dragging = false;
            SetToUIHandler(false);
            return 1;
        }
        auto nextPosition = dragPosition + ToParentLocalPos(g.mousePos) - dragMouse;
        if (IsMinimized()) normalPosition += nextPosition - position;
        position = nextPosition;
        RefreshLayout();
        return 0;
    }

    void UIWindow::HandleESC() { Close(); }
    UIWindow::~UIWindow() { GameBase::instance->RemoveUIModal(this); }

    void UIWindow::Draw() {
        auto const& cfg = skin->window;
        auto& g = *GameBase::instance;
        if (modal) UIWindowRect(g.worldMinXY, g.windowSize, cfg.modalShadeColor, alpha);
        UIWindowRect(worldMinXY, worldSize, cfg.borderColor, alpha);
        auto border = std::max(0.f, cfg.borderWidth);
        UIWindowRect(trans()({ border, border }), (size - border * 2) * worldScale, cfg.backgroundColor, alpha);
        UIWindowRect(trans()({ border, size.y - cfg.titleHeight }),
            XY{ size.x - border * 2, cfg.titleHeight - border } * worldScale, cfg.titleColor, alpha);
    }

    void UIWindow::ChromeButton::Draw() {
        auto& window = *static_cast<UIWindow*>(parent.GetPointer());
        auto const& cfg = skin->window;
        if (focused || hovered) UIWindowRect(worldMinXY, worldSize,
            action == 2 ? cfg.closeHoverColor : cfg.buttonHoverColor, alpha);
        auto color = cfg.textColor;
        auto opacity = enabled ? alpha : alpha * .3f;
        auto rect = [&](XY pos, XY size, float angle = 0.f, XY anchor = XY{}) {
            UIWindowRect(trans()(pos), size * worldScale, color, opacity, angle, anchor);
        };
        auto center = size * .5f;
        if (action == 0) {
            rect(center + XY{ -7, -1 }, { 14, 2 });
            if (window.IsMinimized()) rect(center + XY{ -1, -7 }, { 2, 14 });
        }
        else if (action == 1) {
            auto box = [&](XY p) {
                rect(p, { 14, 2 }); rect(p + XY{ 0, 12 }, { 14, 2 });
                rect(p, { 2, 14 }); rect(p + XY{ 12, 0 }, { 2, 14 });
            };
            if (window.IsMaximized()) box(center + XY{ -4, -4 });
            box(center + XY{ -7, -7 });
        }
        else {
            rect(center, { 18, 2 }, float(M_PI) * .25f, .5f);
            rect(center, { 18, 2 }, -float(M_PI) * .25f, .5f);
        }
    }
}
