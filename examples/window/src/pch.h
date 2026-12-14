#pragma execution_character_set("utf-8")
#pragma once
#include <xx.h>
using namespace xx::literals;
using XY = xx::XY;
using XYi = xx::XYi;

// Keep the RGB bytes intact for picker inputs and controls that handle alpha separately.
constexpr xx::RGBA8 WithAlpha(xx::RGBA8 rgb, uint8_t alpha) {
	rgb.a = alpha;
	return rgb;
}
