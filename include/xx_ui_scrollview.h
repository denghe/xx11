#pragma once
#include "xx_node.h"
#include "xx_scissor.h"
#include "xx_ui_skin.h"

namespace xx {

	// content align: left-top
	struct ScrollView : MouseEventHandlerNode, Scissor {
		static constexpr uint32_t cTypeId{ 0x00000411 };

		XY basePos{}, dragLimit{};
		// Local displacement per update at 1x.
		static constexpr float cMouseWheelBaseSpeed{ 0.108f };
		float mouseWheelY{ cMouseWheelBaseSpeed };
		// Non-negative multiplier of the base speed; 1 is baseline, 0 stops scrolling.
		ScrollView& SetMouseWheelSpeed(float multiplier_);
		float GetMouseWheelSpeed() const;
		// Release velocity is the average drag velocity over the last 0.3 seconds.
		bool inertiaEnabled{ true };
		ScrollView& SetInertiaEnabled(bool enabled_ = true);

		struct ScrollBar : MouseEventHandlerNode {
			static constexpr uint32_t cTypeId{ 0x00000511 };
			bool vertical{}, dragging{};
			float thumbOffset{}, thumbLength{}, dragOffset{};

			void UpdateAppearance();
			void MousePos2Value();
			int32_t OnMouseDown(int32_t btnId_) override;
			int32_t OnMouseMove() override;
			int32_t Update() override;
		};

		// Optional overlay bars: bottom / right, visible only while that axis overflows.
		// Negative values inherit from scrollBarConfig, or the current defaultSkin.
		float scrollBarWidth{ -1.f }, scrollBarHeight{ -1.f };
		float scrollBarAlpha[2]{ -1.f, -1.f };
		Shared<ScrollBarConfig> scrollBarConfig;
		bool scrollBarEnabled[2]{};
		Weak<ScrollBar> scrollBars[2];
		ScrollBarConfig const& GetScrollBarConfig() const;
		// A null config uses defaultSkin; per-axis overrides retain precedence.
		ScrollView& SetScrollBarConfig(Shared<ScrollBarConfig> cfg_);
		// Clear the local config and all per-axis overrides to follow defaultSkin.
		ScrollView& ResetScrollBarConfig();
		float GetScrollBarWidth() const;
		float GetScrollBarHeight() const;
		float GetHorizontalScrollBarAlpha() const;
		float GetVerticalScrollBarAlpha() const;
		// Thickness is in local units; a negative value preserves the current setting.
		ScrollView& SetHorizontalScrollBarEnabled(bool enabled_ = true, float height_ = -1.f);
		ScrollView& SetVerticalScrollBarEnabled(bool enabled_ = true, float width_ = -1.f);
		// Opacity is clamped to [0, 1] and multiplied by the view's alpha.
		ScrollView& SetHorizontalScrollBarAlpha(float alpha_);
		ScrollView& SetVerticalScrollBarAlpha(float alpha_);
		void UpdateScrollBars();

		void Init(int32_t z_, XY const& position_, XY const& anchor_, XY const& scale_,  XY const& size_, XY const& contentSize_);

		template<typename T>
		Shared<T>& MakeContent() {
			auto& c = children[0];
			assert(c->scissor.pointer() == this);
			auto& r = c->Make<T>();
			r->scissor = WeakFromThis(this);
			return r;
		}

		void InitContentSize(XY const& contentSize_, bool resetPosition_ = true);
		void CalcDragLimit(XY const& contentSize_);
		bool UpdateContentPosition(XY pos);

		List<ZNode> tmpZNodes;
		virtual void Draw() override;

		XY mouseDownPos{}, mouseLastPos{};
		virtual int32_t OnMouseDown(int32_t btnId_) override;
		virtual int32_t Update() override;

	private:
		struct DragSample {
			XY movement;
			double duration;
		};
		XY inertiaVelocity{};
		std::deque<DragSample> dragSamples;
		double dragSampleDuration{};
		bool draggingContent{};
		void StopInertia();
		void RecordDragSample(XY movement, float duration);
		bool MoveContent(XY pos);
		ScrollView& SetScrollBarEnabled(int32_t axis, bool enabled_, float thickness_);
		ScrollView& SetScrollBarAlpha(int32_t axis, float alpha_);
		float GetScrollBarAlpha(int32_t axis) const;
	};

}
