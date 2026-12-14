#pragma once
#include "xx_node.h"
#include "xx_scissor.h"
#include "xx_ui_scale9.h"
#include "xx_ui_defaults.h"

namespace xx {

	// Both views use the same track and thumb drawing nodes.
	struct ScrollBarBase : MouseEventHandlerNode {
		static constexpr uint32_t cTypeId{ 0x00000511 };
		bool vertical{}, dragging{};
		float thumbOffset{}, thumbLength{}, dragOffset{};
		float baseColorplus{ 1.f };
		void (*onStateChanged)(ScrollBarBase&, UIState){};

		Scale9& RefTrack() { return At<Scale9>(0); }
		Scale9& RefThumb() { return At<Scale9>(1); }
		void SetDefaults(ScrollBarDefaults const& cfg);
		void SetColorplus(float multiplier);
		void LayoutParts();

	protected:
		void RefreshParts(bool force);
	};

	// Align content to the top-left corner.
	struct ScrollView : MouseEventHandlerNode, Scissor {
		static constexpr uint32_t cTypeId{ 0x00000411 };
		// Recent drag history used to estimate release velocity, in seconds.
		static constexpr double cDragSampleWindow{ 0.3 };
		// Frames longer than this (seconds) cancel inertia.
		static constexpr float cMaxInertiaFrameDelta{ 0.1f };
		// Maximum release speed per axis, in local units per second.
		static constexpr float cMaxInertiaSpeed{ 6000.f };
		// Stop below this speed per axis, in local units per second.
		static constexpr float cMinInertiaSpeed{ 5.f };
		// Exponential decay rate, in inverse seconds; larger values stop sooner.
		static constexpr float cInertiaDecay{ 4.f };

		XY basePos{}, dragLimit{};
		// Local displacement per update at 1x.
		static constexpr float cMouseWheelBaseSpeed{ 0.5f };
		float mouseWheelY{ cMouseWheelBaseSpeed };
		// Non-negative multiplier of the base speed; 1 is baseline, 0 stops scrolling.
		ScrollView& SetMouseWheelSpeed(float multiplier_);
		// Release velocity is averaged over cDragSampleWindow seconds.
		bool inertiaEnabled{ true };
		ScrollView& SetInertiaEnabled(bool enabled_ = true);
		// Disable GPU clipping only when the caller guarantees rendering stays inside the viewport.
		// Hit testing and ancestor / nested clips are preserved. Init keeps this setting.
		ScrollView& SetScissorEnabled(bool enabled_ = true);
		bool IsScissorEnabled() const { return scissorEnabled; }

		struct ScrollBar : ScrollBarBase {
			static constexpr uint32_t cTypeId{ 0x00001511 };
			void TransUpdate() override;
			void UpdateAppearance(bool force = false);
			void MousePos2Value();
			int32_t OnMouseDown(int32_t btnId_) override;
			int32_t OnMouseMove() override;
			int32_t Update() override;
		};

		// Optional overlay bars: bottom / right, visible only while that axis overflows.
		// Optional bars can be created long after Init. Keep only their inputs locally.
		ScrollBarDefaults barDefaults;
		// Negative overrides use barDefaults, including changes from onStateChanged.
		float scrollBarWidth{ -1.f }, scrollBarHeight{ -1.f };
		float scrollBarAlpha[2]{ -1.f, -1.f };
		bool scrollBarEnabled[2]{};
		Weak<ScrollBar> scrollBars[2];
		bool scrollBarsDirty{ true };
		// Thickness is in local units; a negative value preserves the current setting.
		ScrollView& SetHorizontalScrollBarEnabled(bool enabled_ = true, float height_ = -1.f);
		ScrollView& SetVerticalScrollBarEnabled(bool enabled_ = true, float width_ = -1.f);
		// Opacity is clamped to [0, 1] and multiplied by the view's alpha.
		ScrollView& SetHorizontalScrollBarAlpha(float alpha_);
		ScrollView& SetVerticalScrollBarAlpha(float alpha_);
		void UpdateScrollBars();
		void UpdateLayout() override;

		void Init(int64_t z_, XY const& position_, XY const& anchor_, XY const& scale_, XY const& size_, XY const& contentSize_,
			ScrollViewDefaults const& defaults_ = GameBase::instance->uiDefaults.scrollView);
		Scale9& RefBackground() { return At<Scale9>(1); }
		Paddings backgroundPaddings{};
		void (*onStateChanged)(ScrollView&, UIState){};
		ScrollView& SetDefaults(ScrollViewDefaults const& cfg);
		void SetColorplus(float value) { RefBackground().s9.colorplus = value; }
		virtual void TransUpdate() override;

		template<typename T>
		Shared<T>& MakeContent() {
			auto& c = children[0];
			assert(c->scissor.pointer() == this);
			auto& r = c->Make<T>();
			r->scissor = WeakFromThis(this);
			scrollBarsDirty = true;
			return r;
		}

		void InitContentSize(XY const& contentSize_, bool resetPosition_ = true);
		void CalcDragLimit(XY const& contentSize_);
		bool UpdateContentPosition(XY pos);

		List<ZNode> tmpZNodes;
		virtual void Draw() override;

		XY mouseDownPos{}, mouseLastPos{};
		void OnDescendantDrag(XY origin) override;
		virtual int32_t OnMouseDown(int32_t btnId_) override;
		virtual int32_t OnKey(int32_t key_, int32_t action_, int32_t mods_) override;
		virtual void OnKeyboardFocusLost() override;
		virtual int32_t Update() override;

	private:
		bool scissorEnabled{ true };
		struct DragSample {
			XY movement;
			double duration;
		};
		XY inertiaVelocity{};
		std::deque<DragSample> dragSamples;
		double dragSampleDuration{};
		bool draggingContent{};
		Weak<Scale9> background;
		void StopInertia();
		void RecordDragSample(XY movement, float duration);
		bool MoveContent(XY pos);
		void UpdateBackground();
		ScrollView& SetScrollBarEnabled(int32_t axis, bool enabled_, float thickness_);
		ScrollView& SetScrollBarAlpha(int32_t axis, float alpha_);
	};

}
