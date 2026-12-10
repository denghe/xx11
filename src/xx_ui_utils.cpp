#include "xx_ui_utils.h"
#include "xx_ui_colorpicker.h"

namespace xx {

	ColorPickerFrames GetColorPickerFrames() {
		constexpr int32_t cRampSize{ 256 };
		ColorPickerFrames rtv;

		uint8_t white[4]{ 255, 255, 255, 255 };
		rtv.white = MakeShared<GLTexture>(LoadGLTexture(white, 1, 1, GL_RGBA));

		// Premultiplied white with an alpha ramp; the quad shader multiplies
		// the tint with it, so a black tint darkens and a color tint fades in.
		std::vector<uint8_t> rampH(size_t(cRampSize) * 4);
		for (int32_t i = 0; i < cRampSize; ++i) {
			auto a = (uint8_t)i;
			rampH[i * 4 + 0] = rampH[i * 4 + 1] = rampH[i * 4 + 2] = a;
			rampH[i * 4 + 3] = a;
		}
		rtv.rampH = MakeShared<GLTexture>(LoadGLTexture(rampH.data(), cRampSize, 1, GL_RGBA));
		rtv.rampH.tex->SetParm(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);

		// Row 0 is the top of the quad: transparent at the top, opaque at the bottom.
		std::vector<uint8_t> rampV(size_t(cRampSize) * 4);
		for (int32_t i = 0; i < cRampSize; ++i) {
			auto a = (uint8_t)i;
			rampV[i * 4 + 0] = rampV[i * 4 + 1] = rampV[i * 4 + 2] = a;
			rampV[i * 4 + 3] = a;
		}
		rtv.rampV = MakeShared<GLTexture>(LoadGLTexture(rampV.data(), 1, cRampSize, GL_RGBA));
		rtv.rampV.tex->SetParm(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);

		std::vector<uint8_t> hue(size_t(cRampSize) * 4);
		for (int32_t i = 0; i < cRampSize; ++i) {
			auto c = ColorPicker::FromHSV(i / double(cRampSize - 1), 1, 1, 1);
			hue[i * 4 + 0] = c.r;
			hue[i * 4 + 1] = c.g;
			hue[i * 4 + 2] = c.b;
			hue[i * 4 + 3] = 255;
		}
		rtv.hue = MakeShared<GLTexture>(LoadGLTexture(hue.data(), cRampSize, 1, GL_RGBA));
		rtv.hue.tex->SetParm(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
		return rtv;
	}

}
