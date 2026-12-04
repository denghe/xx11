#pragma once
#include "xx_shader_quad.h"

namespace xx {

	// A standalone nine-slice sprite. `center` is a pixel range relative to
	// frame.uvRect. `size` is the desired unscaled output size (zero uses the
	// frame size); `anchor` is normalized from the bottom-left corner.
	struct S9 {
		Frame frame;
		XY pos{};
		XY scale{ 1.f };
		XY texScale{ 1.f }; // scales the fixed border pixels
		XY anchor{ 0.5f };
		XY size{};
		FromTo<XY> center{};
		float radians{};
		float colorplus{ 1.f };
		RGBA8 color{ RGBA8_White };
		bool cacheValid{};
		std::array<Shader_QuadData, 9> cachedQuads{};

		// Rebuild cached draw data after changing any input fields above.
		void Update();
		void Draw() const;
		// cachedQuads.xxxx = xxxx ( do not auto Update )
		S9& SetColorplus(float colorplus_);
		S9& SetColor(RGBA8 color_);
	};

}
