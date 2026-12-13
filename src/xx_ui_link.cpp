#pragma once
#include "xx_ui_link.h"

namespace xx {

	Link& Link::Init(int64_t z_, XY position_, XY anchor_, float fontSize_) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		assert(fontSize_ > 0);
		focused = false;
		z = z_;
		position = position_;
		anchor = anchor_;
		fontSize = fontSize_;

		auto& cfg = skin->link.Get(this);
		Make<Label>()->Init(z + 1, 0, 0, fontSize, cfg.textColor, cfg.colorplus, cfg.font ? cfg.font : skin->font);
		return *this;
	}

	void Link::ApplyLayout() {
		if (children.Empty()) return;
		assert(children.len == 1);
		auto const& cfg = skin->link.Get(this);
		auto& label = RefText();
		label.Init(z + 1, 0, 0, fontSize, cfg.textColor, cfg.colorplus, cfg.font ? cfg.font : skin->font);
		size = label.GetScaledSize();
	}

	int32_t Link::OnMouseMove() {
		auto r = Button::OnMouseMove();
		if (r) {
			Node* root = this;
			while (auto parent = root->parent.TryGetPointer()) root = parent;
			hoverRoot = WeakFromThis(root);
		}
		return r;
	}

	int32_t Link::Update() {
		auto self = SharedFromThis(this);  // A click callback may remove this node.
		if (auto r = Button::Update()) {
			hoverRoot.Reset();
			return r;
		}
		auto& g = *GameBase::instance;
		if (!parent || !focused || g.uiHandler.TryGetPointer() != this) return 0;
		Node* root{};
		for (Node* node = this; node; node = node->parent.TryGetPointer()) {
			if (!node->enabled || !node->IsShown()) return 0;
			root = node;
		}
		if (root == hoverRoot.TryGetPointer() && g.uiCursor_hand.tex) {
			g.uiCursor = g.uiCursor_hand;
		}
		return 0;
	}

	void Link::Draw() {
		if (children.Empty()) return;
		auto& cfg = skin->link.Get(this);
		if (cfg.underlineThickness <= 0) return;
		auto& label = RefText();
		if (!label.IsShown() || label.chars.Empty()) return;
		auto& g = *GameBase::instance;
		auto& frame = g.uiTextInputRect;
		if (!frame) return;
		auto bottom = label.chars[0].offset.y;
		for (auto& c : label.chars) bottom = std::min(bottom, c.offset.y);
		auto pos = label.worldMinXY + XY{ 0, bottom - cfg.underlineOffset - cfg.underlineThickness } * label.worldScale;
		auto scale = XY{ label.size.x, cfg.underlineThickness } * label.worldScale / frame.Size();
		auto color = label.color;
		color.a = (uint8_t)(color.a * label.alpha);
		g.Quad().Draw(frame, frame.uvRect, pos, 0, scale, 0, label.colorplus, color);
	}

}
