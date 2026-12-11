#include "xx_ui_scale9.h"

namespace xx {

	Scale9& Scale9::Init(int32_t z_, XY position_, XY anchor_, XY size_
		, Frame const& frame_, UVRect center_, XY textureScale_, RGBA8 color_, float colorplus_) {
		assert(typeId == cTypeId);
		Set(frame_, center_, textureScale_, color_, colorplus_);
		return Node::InitDerived<Scale9>(z_, position_, anchor_, 1, size_);
	}

	Scale9& Scale9::Init(int32_t z_, XY position_, XY anchor_, XY size_, S9Cfg const& cfg_, float colorplus_) {
		assert(typeId == cTypeId);
		Set(cfg_, colorplus_);
		return Node::InitDerived<Scale9>(z_, position_, anchor_, 1, size_);
	}

	Scale9& Scale9::Set(Frame const& frame_, UVRect center_, XY textureScale_, RGBA8 color_, float colorplus_) {
		s9.frame = frame_;
		s9.center = center_;
		s9.texScale = textureScale_;
		s9.color = color_;
		s9.colorplus = colorplus_;
		return *this;
	}

	Scale9& Scale9::Set(S9Cfg const& cfg_, float colorplus_) {
		Set(cfg_.frame, cfg_.center, cfg_.textureScale, cfg_.color, colorplus_);
		s9.borderFrame = cfg_.borderFrame;
		s9.borderColor = cfg_.borderColor;
		s9.borderThickness = cfg_.borderThickness;
		return *this;
	}

	void Scale9::TransUpdate() {
		s9.pos = worldMinXY;
		s9.size = size;
		s9.scale = worldScale;
		s9.anchor = 0.f;
		s9.Update();
		// Keep the source color intact so repeated refreshes apply alpha only once.
		for (auto& q : s9.cachedQuads) q.color.a = (uint8_t)(s9.color.a * alpha);
		for (auto& q : s9.cachedBorderQuads) q.color.a = (uint8_t)(s9.borderColor.a * alpha);
	}

	void Scale9::Draw() {
		s9.Draw();
	}

}
