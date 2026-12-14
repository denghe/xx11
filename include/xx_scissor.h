#pragma once
#include "xx_gl.h"
#include "xx_prims.h"

namespace xx {

	struct Scissor {
		template<typename Func>
		void DirectDrawTo(XY pos, XY wh, Func&& func) {
			DirectBegin(pos.x, pos.y, wh.x, wh.y);
			try { func(); }
			catch (...) { DirectEnd(); throw; }
			DirectEnd();
		}

		template<typename Func>
		void OffsetDrawTo(XY pos, XY wh, Func&& func) {
			OffsetBegin(pos.x, pos.y, wh.x, wh.y);
			try { func(); }
			catch (...) { OffsetEnd(); throw; }
			OffsetEnd();
		}

	protected:
		void DirectBegin(float x, float y, float w, float h);
		void DirectEnd();
		void OffsetBegin(float x, float y, float w, float h);
		void OffsetEnd();

	private:
		struct SavedState {
			XY windowSize{};
			std::array<uint32_t, 3> blend{};
			RECT rect{};
#if XX_DX_VERSION == 11
			D3D11_VIEWPORT viewport{};
			UINT rectCount{}, viewportCount{};
#else
			D3D12_VIEWPORT viewport{};
#endif
			bool enabled{}, offset{};
		};
		std::vector<SavedState> savedStates;
		void Begin(float x, float y, float w, float h, bool offset);
		void End();
	};

}
