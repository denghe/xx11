#pragma once
#include "xx_gamebase.h"

namespace xx {

	struct InteractionNode : MouseEventHandlerNode {
		static constexpr uint32_t cTypeId{ 0x00000111 };

		virtual void SetFocus();
		virtual void LostFocus();
		// Keep capture until an active press or drag has finished its cleanup.
		virtual bool CanYieldFocus() const { return !pressedInScissor; }
	};

	struct ButtonBase : InteractionNode {
		static constexpr uint32_t cTypeId{ 0x00001111 };
		// Interaction only; derived controls provide drawing and appearance.

		// Ordinary buttons click on press. Clipped buttons wait for a valid release.
		std::function<void()> onClicked;

		ButtonBase& Init(int64_t z_, XY position_, XY anchor_, XY size_);
		// Derived controls implement their action before notifying onClicked.
		virtual void Click();

		int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnMouseMove() override;
		int32_t OnMouseUp(int32_t btnId_) override;
		int32_t Update() override;

	protected:
		XY mouseDownPos{};
		bool ExceededDragThreshold() const;
	};

	// A free-form button has no prescribed children. Assemble them before Commit.
	struct Button : ButtonBase {
		static constexpr uint32_t cTypeId{ 0x000d1111 };
		void (*onStateChanged)(Button&, UIState){};

		Button& Init(int64_t z_, XY position_, XY anchor_, XY size_,
			ButtonDefaults const& cfg = GameBase::instance->uiDefaults.button);
		Button& BeginInit(int64_t z_, XY position_, XY anchor_, XY size_);
		Button& SetDefaults(ButtonDefaults const& cfg);
		Button& Commit();
		void ApplyLayout() override;
	};
}
