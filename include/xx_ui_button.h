#pragma once
#include "xx_gamebase.h"

namespace xx {

	struct InteractionNode : MouseEventHandlerNode {
		static constexpr uint32_t cTypeId{ 0x00000111 };

		virtual void SetFocus();
		virtual void LostFocus();
	};

	struct ButtonBase : InteractionNode {
		static constexpr uint32_t cTypeId{ 0x00001111 };
		// Interaction only; derived controls provide drawing and appearance.

		// Assign a callback.
		std::function<void()> onClicked = [] {
			printf("Button onClicked\n");
		};

		ButtonBase& Init(int64_t z_, XY position_, XY anchor_, XY size_);

		virtual int32_t OnMouseDown(int32_t btnId_) override;
		virtual int32_t OnMouseMove() override;
		virtual int32_t Update() override;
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
