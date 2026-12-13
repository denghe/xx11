#include "xx_ui_skin.h"
#include "xx_ui_dropdownlist.h"
#include "xx_ui_dropdownlist2.h"
#include "xx_ui_scrollview.h"

namespace xx {

	std::pair<bool, bool> detail::GetInteractionSkinState(Node const* node) {
		if (node->IsBaseOf<DropDownList2Item>()) {
			auto item = static_cast<DropDownList2Item const*>(node);
			return { item->enabled && item->owner && item->owner->enabled, item->highLight };
		}
		if (node->IsBaseOf<DropDownListItem>()) {
			auto item = static_cast<DropDownListItem const*>(node);
			return { item->enabled && item->owner->enabled, item->highLight };
		}
		if (node->IsBaseOf<ScrollView::ScrollBar>()) {
			auto view = node->parent.TryGetPointer();
			return { node->enabled && (!view || view->enabled), node->focused };
		}
		return { node->enabled, node->selected || node->focused || node->hovered };
	}
}
