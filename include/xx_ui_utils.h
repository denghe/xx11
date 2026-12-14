#pragma once
#include "xx_frame.h"

namespace xx {

	enum class UIState : uint8_t {
		Normal, Highlight, Disabled, Unknown
	};

	template<typename T>
	void ApplyUIState(T& control, UIState& lastState, UIState state) {
		if (lastState == state) return;
		lastState = state;
		if (control.onStateChanged) control.onStateChanged(control, state);
	}

	inline double Clamp01(double v_) {
		return v_ < 0 ? 0 : (v_ > 1 ? 1 : v_);
	}

	// The blend state expects premultiplied colors.
	inline RGBA8 Premultiply(RGBA8 c_, float alphaMul_) {
		auto a = (uint8_t)(c_.a * alphaMul_);
		return { (uint8_t)(c_.r * a / 255), (uint8_t)(c_.g * a / 255), (uint8_t)(c_.b * a / 255), a };
	}

	inline bool PosInRect(XY pos_, XY size_, XY p_) {
		return p_.x >= pos_.x && p_.y >= pos_.y && p_.x <= pos_.x + size_.x && p_.y <= pos_.y + size_.y;
	}

	struct ColorPickerFrames {
		Frame white, rampH, rampV, hue;
	};

	// Generate resources after renderer initialization, before packing UI frames.
	ColorPickerFrames GetColorPickerFrames();

}
