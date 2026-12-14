#pragma once
#include "xx_queue.h"
#include "xx_scissor.h"
#include "xx_ui_layouter.h"
#include "xx_ui_scrollview.h"

namespace xx {

	// A vertical, virtualized log. Entries keep their measured size after Append.
	// Only the viewport and overscan are attached to RefContent().children.
	struct LogView : MouseEventHandlerNode, Scissor {
		static constexpr uint32_t cTypeId{ 0x00000611 };
		static constexpr int32_t cDefaultMaxLogs{ 100000 };
		static constexpr float cMouseWheelBaseSpeed{ 0.5f };
		// Recent drag history used to estimate release velocity, in seconds.
		static constexpr double cDragSampleWindow{ 0.3 };
		// Frames longer than this (seconds) cancel inertia.
		static constexpr float cMaxInertiaFrameDelta{ 0.1f };
		// Maximum release speed, in local units per second.
		static constexpr float cMaxInertiaSpeed{ 6000.f };
		// Stop below this speed, in local units per second.
		static constexpr float cMinInertiaSpeed{ 5.f };
		// Exponential decay rate, in inverse seconds; larger values stop sooner.
		static constexpr float cInertiaDecay{ 4.f };

		struct Entry {
			Shared<Node> node;
			double top{}, bottom{};
			// Automatic updates are suspended together with offscreen input handlers.
			List<Weak<Node>> suspendedUpdates;
			List<Weak<Node>> suspendedLayouts;
		};

		struct ScrollBar : ScrollBarBase {
			static constexpr uint32_t cTypeId{ 0x00002511 };
			void UpdateAppearance(bool force = false);
			void MousePos2Value();
			int32_t OnMouseDown(int32_t btnId_) override;
			int32_t OnMouseMove() override;
		};

		LogView& Init(int64_t z_, XY position_, XY anchor_, XY scale_, XY size_, int32_t maxLogs_ = cDefaultMaxLogs,
			ScrollViewDefaults const& defaults_ = GameBase::instance->uiDefaults.scrollView);
		Paddings backgroundPaddings{};
		float barWidth{}, barAlpha{};
		void (*onStateChanged)(LogView&, UIState){};
		LogView& SetDefaults(ScrollViewDefaults const& cfg);
		void SetColorplus(float value) { RefBackground().s9.colorplus = value; }
		Node& RefContent() { return At<Node>(0); }
		Scale9& RefBackground() { return At<Scale9>(1); }
		ScrollBar& RefScrollBar() { return At<ScrollBar>(2); }

		// The node must be fully initialized and have no parent. Its anchor and
		// position become top-left aligned; scale and descendant layout are retained.
		template<typename T> requires std::derived_from<T, Node>
		LogView& Append(Shared<T> node_, float height_ = 0.f) {
			assert(node_);
			if (!node_->typeId) node_->typeId = T::cTypeId;
			return AppendNode(std::move(node_), height_);
		}

		// Build one mixed-content entry using the existing Layouter API.
		// For custom controls: layout.target->Make<T>(), Init, then layout.Append.
		template<typename F> requires (!IsShared_v<F> && std::invocable<F, Layouter&>)
		LogView& Append(F&& fill_) {
			auto node = MakeShared<Node>();
			node->typeId = Node::cTypeId;
			Layouter layout;
			layout.bmf = bmf;
			layout.InitBegin(node, z, {}, { 0, 1 }, std::max(1.f, GetContentWidth()));
			fill_(layout);
			layout.InitEnd();
			return Append(std::move(node));
		}

		template<typename S>
		LogView& Text(S const& text_, float fontSize_, float lineHeight_ = 0.f,
			RGBA8 color_ = RGBA8_White, float colorplus_ = 1.f, Shared<BMFont> font_ = {}) {
			return Append([&](Layouter& layout) {
				layout.Text(text_, fontSize_, lineHeight_, color_, colorplus_, VAligns::Center, 0.f, font_);
			});
		}

		LogView& Image(Frame frame_, XY fixedSize_ = 0, bool keepAspect_ = true,
			ImageRadians radians_ = ImageRadians::Zero, RGBA8 color_ = RGBA8_White, float colorplus_ = 1.f);
		LogView& SetFont(Shared<BMFont> font_);
		LogView& SetMaxLogs(int32_t maxLogs_);
		LogView& SetAutoScroll(bool enabled_ = true);
		LogView& SetOverscan(float distance_);
		LogView& SetMouseWheelSpeed(float multiplier_);
		LogView& SetInertiaEnabled(bool enabled_ = true);
		LogView& SetVerticalScrollBarEnabled(bool enabled_ = true, float width_ = -1.f);
		LogView& SetVerticalScrollBarAlpha(float alpha_);
		void ClearLogs();

		int32_t GetMaxLogs() const { return maxLogs; }
		int32_t GetLogCount() const { return logs.Count(); }
		Queue<Entry> const& GetLogs() const { return logs; }
		double GetContentHeight() const;
		float GetContentWidth() const;
		double GetScrollOffset() const { return scrollOffset; }
		double GetMaxScrollOffset() const;
		bool AtEnd() const;
		LogView& ScrollTo(double offset_);
		LogView& ScrollBy(double distance_);
		LogView& ScrollToTop() { return ScrollTo(0); }
		LogView& ScrollToEnd() { return ScrollTo(GetMaxScrollOffset()); }

		// Appends are batched until Update/UpdateLayout. Call Refresh for immediate access
		// to visible children. Resizing changes the viewport, not existing entries.
		void Refresh();
		void UpdateLayout() override;
		void TransUpdate() override;
		void Draw() override;
		void OnDescendantDrag(XY origin) override;
		int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnKey(int32_t key_, int32_t action_, int32_t mods_) override;
		void OnKeyboardFocusLost() override;
		int32_t Update() override;
		~LogView() override;

	private:
		Queue<Entry> logs;
		Shared<BMFont> bmf;
		List<ZNode> tmpZNodes;
		int32_t maxLogs{ cDefaultMaxLogs };
		uint64_t firstLogId{}, firstAttachedId{}, revision{};
		double scrollOffset{};
		float overscan{ 64.f }, mouseWheelSpeed{ cMouseWheelBaseSpeed }, viewportHeight{};
		float scrollBarWidth{ -1.f }, scrollBarAlpha{ -1.f }, inertiaVelocity{};
		bool autoScroll{ true }, scrollBarEnabled{ true }, inertiaEnabled{ true }, dirty{ true }, refreshing{}, dragging{}, wasActive{ true };
		XY mouseLastPos{};
		struct DragSample {
			double movement{}, duration{};
		};
		std::deque<DragSample> dragSamples;
		double dragSampleDuration{};

		LogView& AppendNode(Shared<Node> node_, float height_);
		void Invalidate() { ++revision; dirty = true; }
		bool Trim();
		void Suspend(Entry& entry_);
		void Resume(Entry& entry_);
		bool DetachVisible();
		void RetireChrome();
		void UpdateAppearance();
		float GetScrollBarWidth() const;
		bool IsActive() const;
		bool AcceptsWheel() const;
		void StopInertia();
		void RecordDragSample(double movement, float duration);
	};
}
