#pragma once
#include "xx_ui_scale9.h"

namespace xx {

	// Consume mouse events outside the content area.
	struct Background : MouseEventHandlerNode {
		static constexpr uint32_t cTypeId{ 0x00000211 };

		Weak<Node> content;
		std::function<void()> onOutsideClicked = [] {
			printf("Background Outside clicked.");
		};

		Background& Init(int32_t z_, Weak<Node> contentArea_);
		virtual int32_t OnMouseDown(int32_t btnId_) override;
		virtual int32_t OnMouseMove() override;
		virtual void HandleESC() override;
	};

}
