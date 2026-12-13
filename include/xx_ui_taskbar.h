#pragma once
#include "xx_ui_button.h"
#include <vector>

namespace xx {
    struct Window;

    // Edge-docked in-app task bar. Windows remain siblings and are held weakly.
    struct TaskBar : MouseEventHandlerNode {
        static constexpr uint32_t cTypeId{ 0x00000a11 };

        enum class DockEdge : uint8_t { Bottom, Top, Left, Right };

        struct StartButton : Button {
            static constexpr uint32_t cTypeId{ 0x000a1111 };
            void Draw() override;
        };
        struct TaskButton : Button {
            static constexpr uint32_t cTypeId{ 0x000b1111 };
            Weak<Window> window;
            TaskButton();
            ~TaskButton() override;
            std::string_view GetTitle() const;
            void Draw() override;
        };
        struct PageButton : Button {
            static constexpr uint32_t cTypeId{ 0x000c1111 };
            int32_t direction{};
            void Draw() override;
        };

        TaskBar();
        ~TaskBar() override;
        TaskBar& Init(int64_t z_ = 10000);
        // May be configured before Init; changing it updates maximized Windows.
        TaskBar& SetDockEdge(DockEdge edge_);
        DockEdge GetDockEdge() const { return dockEdge; }
        bool IsVertical() const { return dockEdge == DockEdge::Left || dockEdge == DockEdge::Right; }
        void SetSkin(Shared<Skin> skin_ = {}) override;
        void ApplyLayout() override;
        void RefreshLayout();
        void RegisterWindow(Window* window_);
        void UnregisterWindow(Window* window_);
        void NotifyWindowChanged(Window* window_);
        // Raising a window updates input/draw order immediately; geometry is
        // refreshed once on the next update, including during bulk creation.
        void NotifyWindowRaised(Window* window_, int64_t maxZ_);
        size_t GetWindowCount() const;
        TaskButton* FindButton(Window const* window_) const;
        Window* GetActiveWindow() const;
        void ActivateWindow(Window* window_);
        std::pair<XY, XY> GetWorkAreaWorld() const;
        StartButton& RefStartButton() { return At<StartButton>(0); }
        PageButton& RefPreviousButton() { return At<PageButton>(1); }
        PageButton& RefNextButton() { return At<PageButton>(2); }
        void ScrollPage(int32_t direction_);
        size_t GetFirstVisibleIndex() const;
        size_t GetVisibleWindowCount() const;
        void Draw() override;
        int32_t OnMouseDown(int32_t) override { return 1; }
        int32_t OnMouseMove() override { return 1; }
        int32_t Update() override;

    private:
        struct Entry {
            Weak<Window> window;
            Weak<TaskButton> button;
        };
        std::vector<Entry> entries;
        DockEdge dockEdge{ DockEdge::Bottom };
        size_t firstVisible{}, visibleCount{};
        XY lastWorkMin{}, lastWorkMax{};
        bool hasWorkArea{};
        bool initialized{}, refreshing{}, destroying{};
        bool layoutDirty{ true }, hasLayoutState{};
        Weak<Window> revealWindow;
        struct LayoutState {
            Node const* parent{};
            Node const* scissor{};
            XY viewportMin{}, viewportMax{}, parentScale{}, parentPosition{};
            XY scale{}, position{}, anchor{}, size{};
            float alpha{}, height{}, buttonSize{}, spacing{}, padding{};
            int64_t z{};
            bool enabled{}, visible{};
            DockEdge edge{};
            bool operator==(LayoutState const&) const = default;
        };
        LayoutState lastLayoutState;
        LayoutState CaptureLayoutState() const;
        void CheckWindows();
        void EnsureLayout();
        bool IsManaged(Window const* window_) const;
        void Prune();
        void DetachWindows();
    };
}
