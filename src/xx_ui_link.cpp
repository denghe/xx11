#pragma once
#include "xx_ui_link.h"

namespace xx {

	Link& Link::Init(int64_t z_, XY position_, XY anchor_, float fontSize_, LinkDefaults const& cfg) {
		return BeginInit(z_, position_, anchor_, fontSize_).SetDefaults(cfg).Commit();
	}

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
		label.fontSize = fontSize_;
		label.color = RGBA8_White;
		return *this;
	}

	Link& Link::SetDefaults(LinkDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		underlineThickness = cfg.underlineThickness;
		underlineOffset = cfg.underlineOffset;
		auto& label = RefText();
		label.colorplus = cfg.colorplus;
		label.color = cfg.textColor;
		label.bmf = cfg.font ? cfg.font : GameBase::instance->uiDefaults.font;
		return *this;
	}

	Link& Link::SetColorplus(float v) {
		RefText().colorplus = v;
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
		auto self = SharedFromThis(this);  // A click callback may remove this node.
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
		if (!label.IsShown() || label.chars.Empty()) return;
		auto& g = *GameBase::instance;
		auto& frame = g.uiTextInputRect;
		if (!frame) return;
		auto bottom = label.chars[0].offset.y;
		for (auto& c : label.chars) bottom = std::min(bottom, c.offset.y);
		auto pos = label.worldMinXY + XY{ 0, bottom - underlineOffset - underlineThickness } * label.worldScale;
		auto scale = XY{ label.size.x, underlineThickness } * label.worldScale / frame.Size();
		auto color = label.color;
		color.a = (uint8_t)(color.a * label.alpha);
		g.Quad().Draw(frame, frame.uvRect, pos, 0, scale, 0, label.colorplus, color);
	}

}
