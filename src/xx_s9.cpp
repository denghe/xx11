#include "xx_s9.h"
#include "xx_gamebase.h"

namespace xx {

	void S9::Update() {
		cacheValid = false;
		auto const& rect = frame.uvRect;
		if (!frame.tex || !rect.w || !rect.h) return;
		if (!(center.to.x > center.from.x) || !(center.to.y > center.from.y)
			|| center.from.x < 0.f || center.from.y < 0.f
			|| center.to.x > rect.w || center.to.y > rect.h
			|| texScale.x < 0.f || texScale.y < 0.f) return;

		float width = size.x;
		float height = size.y;
		if (width == 0.f) width = (float)rect.w;
		if (height == 0.f) height = (float)rect.h;
		if (width <= 0.f || height <= 0.f) return;

		// Source cell dimensions, ordered left-to-right and top-to-bottom.
		float srcW[3] = {
			center.from.x,
			center.to.x - center.from.x,
			(float)rect.w - center.to.x
		};
		float srcH[3] = {
			center.from.y,
			center.to.y - center.from.y,
			(float)rect.h - center.to.y
		};

		// Keep borders at their source size unless the requested output is too small.
		float dstW[3] = { srcW[0] * texScale.x, 0.f, srcW[2] * texScale.x };
		float dstH[3] = { srcH[0] * texScale.y, 0.f, srcH[2] * texScale.y }; // top, center, bottom
		if (dstW[0] + dstW[2] > width) {
			auto k = width / (dstW[0] + dstW[2]);
			dstW[0] *= k;
			dstW[2] *= k;
		}
		if (dstH[0] + dstH[2] > height) {
			auto k = height / (dstH[0] + dstH[2]);
			dstH[0] *= k;
			dstH[2] *= k;
		}
		dstW[1] = width - dstW[0] - dstW[2];
		dstH[1] = height - dstH[0] - dstH[2];

		float srcX[3] = {
			(float)rect.x,
			(float)rect.x + center.from.x,
			(float)rect.x + center.to.x
		};
		float srcY[3] = {
			(float)rect.y,
			(float)rect.y + center.from.y,
			(float)rect.y + center.to.y
		};
		float dstX[3] = { 0.f, dstW[0], width - dstW[2] };
		float dstBottomY[3] = { height - dstH[0], dstH[2], 0.f }; // top, center, bottom

		auto cs = std::cos(radians);
		auto sn = std::sin(radians);
		for (int32_t row = 0; row < 3; ++row) {
			auto srcRow = row;
			auto dstRow = row;
			for (int32_t col = 0; col < 3; ++col) {
				auto& q = cachedQuads[row * 3 + col];

				float localX = dstX[col] - anchor.x * width;
				float localY = dstBottomY[dstRow] - anchor.y * height;
				XY scaledOffset{ localX * scale.x, localY * scale.y };
				q.pos = pos + XY{
					scaledOffset.x * cs - scaledOffset.y * sn,
					scaledOffset.x * sn + scaledOffset.y * cs
				};
				q.anchor = { 0.f, 0.f };
				q.scale = {
					srcW[col] ? (dstW[col] / srcW[col]) * scale.x : 0.f,
					srcH[srcRow] ? (dstH[dstRow] / srcH[srcRow]) * scale.y : 0.f
				};
				q.radians = radians;
				q.colorplus = colorplus;
				q.color = color;
				q.texRect = {
					(uint16_t)srcX[col],
					(uint16_t)srcY[srcRow],
					(uint16_t)srcW[col],
					(uint16_t)srcH[srcRow]
				};
			}
		}
		cacheValid = true;
	}

	void S9::Draw() const {
		if (!cacheValid || !frame.tex) return;
		auto qs = GameBase::instance->Quad().Alloc(*frame.tex, (int32_t)cachedQuads.size());
		std::copy(cachedQuads.begin(), cachedQuads.end(), qs);
	}

	S9& S9::SetColorplus(float colorplus_) {
		colorplus = colorplus_;
		for (auto& q : cachedQuads) q.colorplus = colorplus_;
		return *this;
	}

	S9& S9::SetColor(RGBA8 color_) {
		color = color_;
		for (auto& q : cachedQuads) q.color = color_;
		return *this;
	}

}
