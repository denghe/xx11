#include "xx_ui_scale9.h"
#include "xx_gamebase.h"

namespace xx {

	Scale9& Scale9::Init(int32_t z_, XY position_, XY anchor_, XY size_) {
		auto const& appearance = skin->scale9.background;
		return Init(z_, position_, anchor_, size_, appearance.frame, appearance.center,
			appearance.textureScale, appearance.color);
	}

	Scale9& Scale9::Init(int32_t z_, XY position_, XY anchor_, XY size_
		, Frame const& frame_, UVRect center_, XY textureScale_, RGBA8 color_) {
		assert(typeId == cTypeId);
		frame = frame_;
		center = center_;
		textureScale = textureScale_;
		color = color_;
		Node::InitDerived<Scale9>(z_, position_, anchor_, 1, size_);
		return *this;
	}

	Scale9& Scale9::SetAppearance() {
		auto const& appearance = skin->scale9.background;
		return SetAppearance(appearance.frame, appearance.center, appearance.textureScale, appearance.color);
	}

	Scale9& Scale9::SetAppearance(Frame const& frame_, UVRect center_, XY textureScale_, RGBA8 color_) {
		frame = frame_;
		center = center_;
		textureScale = textureScale_;
		color = color_;
		UpdateS9();
		return *this;
	}

	void Scale9::UpdateS9() {
		s9.frame.tex = frame.tex;
		s9.frame.uvRect = frame.uvRect;
		s9.center = {
			XY{ center.x, center.y },
			XY{ center.x + center.w, center.y + center.h }
		};
		s9.pos = worldMinXY;
		s9.size = worldSize;
		s9.anchor = 0.f;
		s9.texScale = textureScale * worldScale;
		s9.color = { color.r, color.g, color.b, (uint8_t)(color.a * alpha) };
		s9.colorplus = colorplus;
		s9.Update();
		isDirty = false;
	}

	void Scale9::TransUpdate() {
		UpdateS9();
	}

	void Scale9::Draw() {
		if (isDirty) UpdateS9();
		if (s9.colorplus != colorplus) s9.SetColorplus(colorplus);
		s9.Draw();
	}

}
