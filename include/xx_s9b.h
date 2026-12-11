#pragma once
#include "xx_s9.h"

namespace xx {

	// A nine-slice sprite with a separately textured border drawn behind it.
	// The border frame contains the body's source rectangle, centered within it;
	// its stretch region has the same dimensions as `center`. Its extra source
	// pixels determine the outward padding, following the body's texScale clamp.
	struct S9B : S9 {
		// Optional: an empty frame draws only the body. Call Update() after changes.
		Frame borderFrame;
		RGBA8 borderColor{ RGBA8_White };
		// Thickness ratio (0 ~ n) on the source ring: 1 keeps it, 0 hides it.
		float borderThickness{ 1.f };
		bool borderCacheValid{};
		std::array<Shader_QuadData, 9> cachedBorderQuads{};

		void Update();
		void Draw() const;
		// Brightness affects both layers; their tint colors are independent.
		S9B& SetColorplus(float colorplus_);
		S9B& SetColor(RGBA8 color_);
		S9B& SetBorderColor(RGBA8 color_);
	};

}
