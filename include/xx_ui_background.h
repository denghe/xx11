#pragma once
#include "xx_node.h"
#include <functional>

namespace xx {

	// Transparent, window-wide input blocker. Place interactive content above it in z.
	// Swallows mouse presses and movement. Outside left presses and Escape request dismissal.
	struct Background : MouseEventHandlerNode {
		static constexpr uint32_t cTypeId{ 0x00000211 };
		enum class DismissReason : uint8_t { OutsideClick, Escape, Programmatic };

		Weak<Node> content;
		std::function<void(DismissReason)> onDismiss;
		// Legacy fallback for all reasons when onDismiss is empty.
		std::function<void()> onOutsideClicked;

		Background& Init(int64_t z_, Weak<Node> contentArea_);
		void RequestDismiss(DismissReason reason = DismissReason::Programmatic);
		void TransUpdate() override;
		void UpdateLayout() override;
		int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnMouseMove() override;
		void HandleESC() override;
	};

}
