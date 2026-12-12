#pragma once
#include "xx_ui_label.h"
#include "xx_ui_button.h"
#include "xx_ui_scrollview.h"

namespace xx {

    // An in-app window. Add sibling windows to an InitRoot node.
    struct UIWindow : MouseEventHandlerNode {
        static constexpr uint32_t cTypeId{ 0x00000811 };
        enum class State { Normal, Minimized, Maximized };

        struct ChromeButton : Button {
            static constexpr uint32_t cTypeId{ 0x00091111 };
            int32_t action{}; // minimize, maximize / restore, close
            void Draw() override;
        };

        std::function<void()> onResized = [] {};
        std::function<void()> onClosed = [] {};

        UIWindow& Init(int32_t z_, XY position_, XY anchor_, XY size_, std::string_view title_);
        UIWindow& SetTitle(std::string_view title_);
        UIWindow& SetModal(bool modal_ = true);
        void BringToFront();
        void Minimize();
        void Maximize();
        void Restore();
        void Close();
        bool IsModal() const { return modal; }
        bool IsMinimized() const { return state == State::Minimized; }
        bool IsMaximized() const { return state == State::Maximized; }
        void RefreshLayout();
        void SetSkin(Shared<Skin> skin_ = {}) override;

        Label& RefTitle() { return At<Label>(0); }
        ScrollView& RefContent() { return At<ScrollView>(1); }
        ChromeButton& RefMinimizeButton() { return At<ChromeButton>(2); }
        ChromeButton& RefMaximizeButton() { return At<ChromeButton>(3); }
        ChromeButton& RefCloseButton() { return At<ChromeButton>(4); }
        template<typename T> Shared<T>& MakeContent() { return RefContent().MakeContent<T>(); }

        // Called by Skin before computing world transforms.
        void ApplyLayout();
        void TransUpdate() override;
        void Draw() override;
        void OnDescendantMouseDown() override;
        int32_t OnMouseDown(int32_t btnId_) override;
        int32_t OnMouseMove() override;
        int32_t OnMouseUp(int32_t btnId_) override;
        int32_t Update() override;
        void HandleESC() override;
        ~UIWindow() override;

    private:
        State state{ State::Normal }, beforeMinimize{ State::Normal };
        XY normalPosition{}, normalAnchor{}, normalSize{}, lastContentSize{};
        XY dragMouse{}, dragPosition{};
        std::string title;
        bool modal{}, dragging{}, initialized{}, closed{};
        void SaveNormalBounds();
        void ReleaseInput();
    };
}
