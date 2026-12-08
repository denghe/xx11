#pragma once
#include "xx_node.h"

namespace xx {

	struct InteractionNode : MouseEventHandlerNode {
        static constexpr uint32_t cTypeId{ 0x00000111 };

		virtual void SetFocus();
		virtual void LostFocus();
	};

	struct Button : InteractionNode {
		static constexpr uint32_t cTypeId{ 0x00001111 };
		// Interaction only; derived controls provide drawing and appearance.

		// Assign a callback.
		std::function<void()> onClicked = [] {
			printf("Button onClicked\n");
		};

		Button& Init(int32_t z_, XY position_, XY anchor_, XY size_);

		virtual int32_t OnMouseDown(int32_t btnId_) override;
		virtual int32_t OnMouseMove() override;
		virtual int32_t Update() override;
	};

}
