#pragma once
#include "xx_ui_scale9.h"

namespace xx {

	struct InteractionNode : MouseEventHandlerNode {
        static constexpr uint32_t cTypeId{ 0x00000111 };

		virtual void SetFocus();
		virtual void LostFocus();
	};

	struct Button : InteractionNode {
		static constexpr uint32_t cTypeId{ 0x00001111 };

		// need override
		std::function<void()> onClicked = [] {
			printf("Button onClicked\n");
		};

		Button& Init(int32_t z_, XY position_, XY anchor_, XY size_);

		virtual int32_t OnMouseDown(int32_t btnId_) override;
		virtual int32_t OnMouseMove() override;
		virtual int32_t Update() override;
	};

}
