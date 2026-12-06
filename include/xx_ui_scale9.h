#pragma once
#include "xx_node.h"
#include "xx_gamebase.h"
#include "xx_s9.h"

namespace xx {

	struct Scale9 : Node {
		static constexpr uint32_t cTypeId{ 0x00000041 };
		Frame frame;
		UVRect center{ 2, 2, 2, 2 };
		XY textureScale{ 3, 3 };
		RGBA8 color{ RGBA8_White };
		float colorplus{ 1.f };
		S9 s9;

		// Can be called repeatedly.
		Scale9& Init(int32_t z_, XY position_, XY anchor_, XY size_);
		Scale9& Init(int32_t z_, XY position_, XY anchor_, XY size_, Frame const& frame_, UVRect center_
			, XY textureScale_ = { 3, 3 }, RGBA8 color_ = RGBA8_White);

		// Copy this node's skin appearance, or explicitly supplied drawing inputs.
		Scale9& SetAppearance();
		Scale9& SetAppearance(Frame const& frame_, UVRect center_
			, XY textureScale_ = { 3, 3 }, RGBA8 color_ = RGBA8_White);

	private:
		void UpdateS9();
	public:
		virtual void TransUpdate() override;
		virtual void Draw() override;
	};

}
