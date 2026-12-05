#pragma once
#include "xx_node.h"
#include "xx_gamebase.h"
#include "xx_s9.h"

namespace xx {

	struct Scale9 : Node {
		static constexpr uint32_t cTypeId{ 0x00000041 };
		Scale9Config cfg;
		S9 s9;

		// Can be called repeatedly.
		Scale9& Init(int32_t z_, XY position_, XY anchor_, XY size_, Shared<Scale9Config> cfg_ = {});
		Scale9& Init(int32_t z_, XY position_, XY anchor_, XY size_, Scale9Config const& cfg_);

		Scale9& SetConfig(Shared<Scale9Config> cfg_ = {});
		Scale9& SetConfig(Scale9Config const& cfg_);

	private:
		void UpdateS9();
	public:
		virtual void TransUpdate() override;
		virtual void Draw() override;
	};

}
