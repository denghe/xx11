#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_scrollview.h"
#include "xx_ui_taskbar.h"

namespace xx {

    // An in-app window. Add sibling windows to an InitRoot node.
    struct Window : MouseEventHandlerNode {
        static constexpr uint32_t cTypeId{ 0x00000811 };
        enum class State { Normal, Minimized, Maximized };

        struct ChromeButton : ButtonBase {
            static constexpr uint32_t cTypeId{ 0x00091111 };
            int32_t action{}; // minimize, maximize / restore, close
            void (*onStateChanged)(ChromeButton&, UIState){};
            void ApplyLayout() override {
                if (onStateChanged) ApplyUIState(*this, lastState, GetState());
            }
            void Draw() override;
        };

        std::function<void()> onResized = [] {};
        std::function<void()> onClosed = [] {};

        WindowChrome chrome;
        void (*onStateChanged)(Window&, UIState){};
        Window& Init(int64_t z_, XY position_, XY anchor_, XY size_, std::string_view title_,
            WindowDefaults const& defaults_ = GameBase::instance->uiDefaults.window,
            ScrollViewDefaults const& scrollDefaults_ = GameBase::instance->uiDefaults.scrollView);
        Window& SetDefaults(WindowDefaults const& defaults_);
        Window& SetTitle(std::string_view title_);
        std::string_view GetTitle() const { return title; }
        Window& SetIcon(Frame icon_ = {});
        Frame const& GetIcon() const { return icon; }
        // Hidden buttons leave room for the title; works before or after Init.
        Window& SetChromeButtonsVisible(bool minimize_ = true, bool maximize_ = true, bool close_ = true);
        // Independent controls: both sides keep weak references, without reparenting.
        Window& SetTaskBar(Weak<TaskBar> taskBar_ = {});
        Weak<TaskBar> const& GetTaskBar() const { return taskBar; }
        Window& SetModal(bool modal_ = true);
        void BringToFront();
        void Minimize();
        void Maximize();
        void Restore();
        void Close();
        bool IsModal() const { return modal; }
        bool IsMinimized() const { return state == State::Minimized; }
        bool IsMaximized() const { return state == State::Maximized; }
        bool IsClosed() const { return closed; }
        bool IsActive() const;
        void RefreshLayout();

        Label& RefTitle() { return At<Label>(0); }
        ScrollView& RefContent() { return At<ScrollView>(1); }
        ChromeButton& RefMinimizeButton() { return At<ChromeButton>(2); }
        ChromeButton& RefMaximizeButton() { return At<ChromeButton>(3); }
        ChromeButton& RefCloseButton() { return At<ChromeButton>(4); }
        Scale9& RefBackground() { return At<Scale9>(5); }
        template<typename T> Shared<T>& MakeContent() { return RefContent().MakeContent<T>(); }

        void ApplyLayout() override;
        void TransUpdate() override;
        void Draw() override;
        void OnDescendantMouseDown() override;
        int32_t OnMouseDown(int32_t btnId_) override;
        int32_t OnMouseMove() override;
        int32_t OnMouseUp(int32_t btnId_) override;
        int32_t Update() override;
        void HandleESC() override;
        ~Window() override;

    private:
        friend struct TaskBar;
        friend struct Node;
        State state{ State::Normal }, beforeMinimize{ State::Normal };
        XY normalPosition{}, normalAnchor{}, normalSize{}, lastContentSize{};
        XY dragMouse{}, dragPosition{};
        std::string title;
        Frame icon;
        Weak<TaskBar> taskBar;
        std::array<bool, 3> chromeButtonsVisible{ true, true, true };
        bool modal{}, dragging{}, initialized{}, closed{}, taskBarMinimized{}, taskBarLayoutPending{};
        void DetachDestroyedTaskBar(TaskBar* taskBar_);
        void SaveNormalBounds();
        void ReleaseInput();
    };
}
