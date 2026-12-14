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

		// One texel per cell. Shifting the source rect by one column selects the
		// complementary mask so each checker color can have its own opacity.
		constexpr int32_t side = 64;
		RGBA8 checker[side][side + 1];
		for (int32_t y = 0; y < side; ++y) {
			for (int32_t x = 0; x <= side; ++x) {
				checker[y][x] = ((x + y) & 1) ? RGBA8_Zero : RGBA8_White;
			}
		}
		rtv.checker = MakeShared<GLTexture>(LoadGLTexture(checker, side + 1, side, GL_RGBA));
		return rtv;
	}

	void ColorPickerFrames::DrawChecker(XY pos, XY size, XY scale, float cell, RGBA8 color0, RGBA8 color1, float alpha) const {
		cell = std::max(2.f, cell);
		auto whole = (size / cell).As<int32_t>();
		// Nearest texture sampling and rasterized cell edges round differently at
		// half pixels. Only group cells on axes with an integral pixel stride.
		auto stride = scale * cell;
		auto maxCols = checker && stride.x == std::round(stride.x) ? checker.uvRect.w - 1 : 1;
		auto maxRows = checker && stride.y == std::round(stride.y) ? int(checker.uvRect.h) : 1;
		auto tiled = checker && checker.uvRect.w >= 2 && checker.uvRect.h && (maxCols > 1 || maxRows > 1);
		if (!tiled) maxCols = maxRows = 1;
		RGBA8 colors[]{ Premultiply(color0, alpha), Premultiply(color1, alpha) };
		auto& q = GameBase::instance->Quad();
		// Draw complete cells together. Stretch a single texel over a partial edge.
		for (int32_t row = 0; row * cell < size.y;) {
			auto rows = std::clamp(whole.y - row, 1, maxRows);
			for (int32_t col = 0; col * cell < size.x;) {
				auto cols = std::clamp(whole.x - col, 1, maxCols);
				auto offset = XY{ col, row } * cell;
				auto extent = XY{ std::min(cols * cell, size.x - offset.x), std::min(rows * cell, size.y - offset.y) };
				auto origin = pos + offset * scale;
				if (!tiled) {
					q.Draw(white.tex, white.uvRect, origin, 0, extent * scale / white.Size(), 0, 1.f, colors[(row + col) & 1]);
				} else {
					auto uv = checker.uvRect;
					uv.w = (uint16_t)cols;
					uv.h = (uint16_t)rows;
					auto step = extent * scale / XY{ cols, rows };
					// Texture rows start at the top, local rows at the bottom.
					auto first = (row + col + rows - 1) & 1;
					auto pair = q.Alloc(checker.tex, 2);
					pair[0].Fill(uv, origin, 0, step, 0, 1.f, colors[first]);
					++uv.x;
					pair[1].Fill(uv, origin, 0, step, 0, 1.f, colors[1 - first]);
				}
				col += cols;
			}
			row += rows;
		}
	}

}
