#pragma once
#include "xx_node.h"
#include "xx_gamebase.h"
#include "xx_s9b.h"

namespace xx {

	struct Scale9 : Node {
		static constexpr uint32_t cTypeId{ 0x00000041 };
		// Local appearance inputs; FillTrans applies the node transform and alpha to the cache.
		S9B s9{};

		// Can be called repeatedly.
		Scale9& Init(int32_t z_, XY position_, XY anchor_, XY size_, Frame const& frame_, UVRect center_
			, XY textureScale_ = 1, RGBA8 color_ = RGBA8_White, float colorplus_ = 1.f);
		Scale9& Init(int32_t z_, XY position_, XY anchor_, XY size_, S9Cfg const& cfg_, float colorplus_ = 1.f);

		// Copy drawing inputs; call FillTrans after completing changes.
		Scale9& Set(Frame const& frame_, UVRect center_
			, XY textureScale_ = 1, RGBA8 color_ = RGBA8_White, float colorplus_ = 1.f);
		// Apply a complete skin appearance, including clearing an empty border.
		Scale9& Set(S9Cfg const& cfg_, float colorplus_ = 1.f);

		virtual void TransUpdate() override;
		virtual void Draw() override;
	};

}
