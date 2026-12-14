#pragma once
#include "xx_ui_link.h"

namespace xx {

	Link& Link::BeginInit(int64_t z_, XY position_, XY anchor_, float fontSize_) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		assert(fontSize_ > 0);
		focused = false;
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		z = z_;
		position = position_;
		anchor = anchor_;
		auto& label = *Make<Label>();
		label.z = z + 1;
		label.anchor = 0;
		label.txt.fontSize = fontSize_;
		label.txt.color = RGBA8_White;
		return *this;
	}

	Link& Link::SetDefaults(LinkDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		underlineThickness = cfg.underlineThickness;
		underlineOffset = cfg.underlineOffset;
		auto& label = RefText();
		label.txt.colorplus = cfg.colorplus;
		label.txt.color = cfg.textColor;
		label.txt.bmf = cfg.font ? cfg.font : GameBase::instance->uiDefaults.font;
		return *this;
	}

	Link& Link::SetColorplus(float v) {
		RefText().txt.colorplus = v;
		return *this;
	}

	Link& Link::Commit() {
		RefText().RebuildGlyphs();
		FillTransRecursive();
		return *this;
	}

	void Link::ApplyLayout() {
		if (children.Empty()) return;
		ApplyUIState(*this, lastState, GetState());
		size = RefText().GetScaledSize();
	}

	int32_t Link::OnMouseMove() {
		auto r = ButtonBase::OnMouseMove();
		if (r) {
			Node* root = this;
			while (auto parent = root->parent.TryGetPointer()) root = parent;
			hoverRoot = WeakFromThis(root);
		}
		return r;
	}

	int32_t Link::Update() {
		auto self = SharedFromThis(this);  // Focus changes may remove this node.
		if (auto r = ButtonBase::Update()) {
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
		if (underlineThickness <= 0) return;
		auto& label = RefText();
		if (!label.IsShown() || label.txt.chars.Empty()) return;
		auto& g = *GameBase::instance;
		auto& frame = g.uiTextInputRect;
		if (!frame) return;
		auto bottom = label.txt.glyphMin.y;
		auto pos = label.worldMinXY + XY{ 0, bottom - underlineOffset - underlineThickness } * label.worldScale;
		auto scale = XY{ label.size.x, underlineThickness } * label.worldScale / frame.Size();
		auto color = label.txt.color;
		color.a = (uint8_t)(color.a * label.alpha);
		g.Quad().Draw(frame, frame.uvRect, pos, 0, scale, 0, label.txt.colorplus, color);
	}

}
