#pragma once
#include "xx_ui_colorpicker.h"
#include "xx_ui_slider.h"
#include "xx_gamebase.h"
#include "xx_glfw.h"

namespace xx {

	namespace {

		// Gradients are generated once, on first draw, so the control needs no assets.
		struct ColorPickerTextures {
			Shared<GLTexture> white, rampH, rampV, hue;
		};

		ColorPickerTextures const& GetColorPickerTextures() {
			static ColorPickerTextures textures = [] {
				constexpr int32_t cRampSize{ 256 };
				ColorPickerTextures rtv;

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
				rtv.rampH->SetParm(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);

				// Row 0 is the top of the quad: transparent at the top, opaque at the bottom.
				std::vector<uint8_t> rampV(size_t(cRampSize) * 4);
				for (int32_t i = 0; i < cRampSize; ++i) {
					auto a = (uint8_t)i;
					rampV[i * 4 + 0] = rampV[i * 4 + 1] = rampV[i * 4 + 2] = a;
					rampV[i * 4 + 3] = a;
				}
				rtv.rampV = MakeShared<GLTexture>(LoadGLTexture(rampV.data(), 1, cRampSize, GL_RGBA));
				rtv.rampV->SetParm(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);

				std::vector<uint8_t> hue(size_t(cRampSize) * 4);
				for (int32_t i = 0; i < cRampSize; ++i) {
					auto c = ColorPicker::FromHSV(i / double(cRampSize - 1), 1, 1, 1);
					hue[i * 4 + 0] = c.r;
					hue[i * 4 + 1] = c.g;
					hue[i * 4 + 2] = c.b;
					hue[i * 4 + 3] = 255;
				}
				rtv.hue = MakeShared<GLTexture>(LoadGLTexture(hue.data(), cRampSize, 1, GL_RGBA));
				rtv.hue->SetParm(GL_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
				return rtv;
			}();
			return textures;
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

	}

	RGBA8 ColorPicker::FromHSV(double h_, double s_, double v_, double a_) {
		h_ -= std::floor(h_);
		s_ = Clamp01(s_);
		v_ = Clamp01(v_);
		a_ = Clamp01(a_);
		auto i = std::floor(h_ * 6);
		auto f = h_ * 6 - i;
		auto p = v_ * (1 - s_);
		auto q = v_ * (1 - f * s_);
		auto t = v_ * (1 - (1 - f) * s_);
		double r{}, g{}, b{};
		switch (int32_t(i) % 6) {
		case 0: r = v_; g = t; b = p; break;
		case 1: r = q; g = v_; b = p; break;
		case 2: r = p; g = v_; b = t; break;
		case 3: r = p; g = q; b = v_; break;
		case 4: r = t; g = p; b = v_; break;
		default: r = v_; g = p; b = q; break;
		}
		return { (uint8_t)(r * 255 + 0.5), (uint8_t)(g * 255 + 0.5), (uint8_t)(b * 255 + 0.5), (uint8_t)(a_ * 255 + 0.5) };
	}

	void ColorPicker::ToHSV(RGBA8 c_, double& h_, double& s_, double& v_) {
		auto r = c_.r / 255.0, g = c_.g / 255.0, b = c_.b / 255.0;
		auto mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
		auto d = mx - mn;
		v_ = mx;
		s_ = mx <= 0 ? 0 : d / mx;
		if (d <= 0) {
			h_ = 0;
			return;
		}
		if (mx == r) h_ = (g - b) / d;
		else if (mx == g) h_ = 2 + (b - r) / d;
		else h_ = 4 + (r - g) / d;
		h_ /= 6;
		if (h_ < 0) h_ += 1;
	}

	std::string ColorPicker::ToHex(RGBA8 c_, bool withAlpha_) {
		if (withAlpha_) return std::format("#{:02X}{:02X}{:02X}{:02X}", c_.r, c_.g, c_.b, c_.a);
		return std::format("#{:02X}{:02X}{:02X}", c_.r, c_.g, c_.b);
	}

	ColorPicker& ColorPicker::Init(int32_t z_, XY position_, XY anchor_, XY size_
		, RGBA8 color_, bool alphaEnabled_) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		assert(size_.x > 0 && size_.y > 0);
		z = z_;
		position = position_;
		anchor = anchor_;
		size = size_;
		alphaEnabled = alphaEnabled_;
		focused = false;
		dragging = Parts::None;

		double h{}, s{}, v{};
		ToHSV(color_, h, s, v);
		hue = s > 0 ? h : 0;
		saturation = s;
		value = v;
		alphaValue = color_.a / 255.0;
		color = colorBak = color_;

		Make<Label>();
		FillTrans();
		FillTransRecursive();
		TryRegisterAutoUpdate();
		return *this;
	}

	ColorPicker& ColorPicker::SetColor(RGBA8 color_) {
		double h{}, s{}, v{};
		ToHSV(color_, h, s, v);
		if (s > 0) hue = h;               // gray keeps the current hue
		if (v > 0) saturation = s;         // black keeps the current saturation
		value = v;
		alphaValue = color_.a / 255.0;
		color = colorBak = color_;
		return *this;
	}

	ColorPicker& ColorPicker::SetColorEx(RGBA8 color_) {
		SetColor(color_);
		FillTransRecursive();
		onChanged(color);
		return *this;
	}

	ColorPicker& ColorPicker::SetHSV(double h_, double s_, double v_, double a_) {
		hue = h_ - std::floor(h_);
		saturation = Clamp01(s_);
		value = Clamp01(v_);
		if (a_ >= 0) alphaValue = Clamp01(a_);
		SyncColor();
		colorBak = color;
		return *this;
	}

	ColorPicker& ColorPicker::SetHSVEx(double h_, double s_, double v_, double a_) {
		SetHSV(h_, s_, v_, a_);
		FillTransRecursive();
		onChanged(color);
		return *this;
	}

	void ColorPicker::SyncColor() {
		color = FromHSV(hue, saturation, value, alphaEnabled ? alphaValue : 1);
	}

	ColorPicker::Parts ColorPicker::HitTest(XY localPos_) const {
		if (PosInRect(svPos, svSize, localPos_)) return Parts::SV;
		if (PosInRect(huePos, hueSize, localPos_)) return Parts::Hue;
		if (alphaEnabled && PosInRect(alphaPos, alphaSize, localPos_)) return Parts::Alpha;
		return Parts::None;
	}

	void ColorPicker::Layout() {
		auto const& p = skin->colorPicker.Get(this).paddings;
		auto contentPos = p.LeftBottom();
		auto contentSize = size - p.Total();
		auto bars = alphaEnabled ? 2.f : 1.f;
		auto barsHeight = barHeight * bars + gap * bars;
		auto previewW = std::max(0.f, previewWidth);

		svSize = { std::max(0.f, contentSize.x - (previewW > 0.f ? previewW + gap : 0.f))
			, std::max(0.f, contentSize.y - barsHeight) };
		svPos = contentPos + XY{ 0, barsHeight };
		hueSize = { std::max(0.f, contentSize.x), barHeight };
		huePos = contentPos + XY{ 0, alphaEnabled ? barHeight + gap : 0.f };
		alphaSize = hueSize;
		alphaPos = contentPos;

		auto textHeight = showHexText ? fontSize : 0.f;
		auto textGap = showHexText ? gap * 0.5f : 0.f;
		previewSize = { previewW, std::max(0.f, svSize.y - textHeight - textGap) };
		previewPos = { svPos.x + svSize.x + gap, svPos.y + textHeight + textGap };
		textPos = { previewPos.x + previewW * 0.5f, svPos.y };

		layoutValid = svSize.x > 0 && svSize.y > 0 && hueSize.x > 0 && hueSize.y > 0
			&& (previewW <= 0.f || previewSize.y > 0);
	}

	void ColorPicker::TransUpdate() {
		MouseEventHandlerNode::TransUpdate();
		auto const& cfg = skin->colorPicker.Get(this);
		background.frame = cfg.background.frame;
		background.center = cfg.background.center;
		background.texScale = cfg.background.textureScale;
		background.color = cfg.background.color;
		background.colorplus = cfg.colorplus;
		background.pos = worldMinXY;
		background.size = size;
		background.scale = worldScale;
		background.anchor = 0;
		background.Update();
		// Keep the source color intact so repeated refreshes apply alpha only once.
		for (auto& q : background.cachedQuads) q.color.a = (uint8_t)(background.color.a * alpha);

		Layout();
		if (children.len < 1) return;
		auto& label = RefHexText();
		label.visible = showHexText;
		label.position = textPos;
		label.anchor = { 0.5f, 0 };
		if (showHexText) {
			auto txt = colorToString(color);
			if (txt != labelText) {
				labelText = std::move(txt);
				label.SetText(labelText);
			}
		}
		label.FillTrans();
	}

	void ColorPicker::MousePos2Value() {
		auto p = ToLocalPos(GameBase::instance->mousePos);
		auto ratioX = [&](XY pos_, XY size_) {
			return size_.x > 0 ? Clamp01((p.x - pos_.x) / size_.x) : 0;
		};
		auto ratioY = [&](XY pos_, XY size_) {
			return size_.y > 0 ? Clamp01((p.y - pos_.y) / size_.y) : 0;
		};
		switch (dragging) {
		case Parts::SV:
			saturation = ratioX(svPos, svSize);
			value = ratioY(svPos, svSize);
			break;
		case Parts::Hue:
			hue = ratioX(huePos, hueSize);
			break;
		case Parts::Alpha:
			alphaValue = ratioX(alphaPos, alphaSize);
			break;
		default:
			return;
		}
		SyncColor();
		FillTransRecursive();
	}

	void ColorPicker::DragEnd() {
		if (dragging == Parts::None) return;
		dragging = Parts::None;
		if (colorBak != color) {
			colorBak = color;
			onChanged(color);
		}
	}

	int32_t ColorPicker::OnMouseDown(int32_t btnId_) {
		if (!enabled || !visible) return 0;
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT) return 0;
		if (!layoutValid) return 0;
		auto& g = *GameBase::instance;
		if (auto handler = g.uiHandler.TryGetPointer(); handler && handler != this) {
			for (int32_t i = 0; i <= GLFW_MOUSE_BUTTON_LAST; ++i) {
				if (g.mouse[i]) return 1;
			}
			if (!handler->IsBaseOf<InteractionNode>()) return 1;
			if (handler->IsBaseOf<Slider>() && static_cast<Slider*>(handler)->blockMoving) return 1;
			if (handler->IsBaseOf<ColorPicker>() && static_cast<ColorPicker*>(handler)->dragging != Parts::None) return 1;
			static_cast<InteractionNode*>(handler)->LostFocus();
			if (g.uiHandler) return 1;
		}
		auto part = HitTest(ToLocalPos(g.mousePos));
		if (part == Parts::None) return 1;    // inside the control, but not on a region
		if (!focused) SetFocus();
		else SetToUIHandler(true);
		dragging = part;
		colorBak = color;
		MousePos2Value();
		return 1;
	}

	int32_t ColorPicker::OnMouseMove() {
		if (!enabled || !visible) return 0;
		auto& g = *GameBase::instance;
		auto handler = g.uiHandler.TryGetPointer();
		if (handler != this) {
			for (int32_t i = 0; i <= GLFW_MOUSE_BUTTON_LAST; ++i) {
				if (g.mouse[i]) return 0;
			}
			if (handler) {
				if (scissor || handler == scissor || (handler->z >= z && handler->PosInArea(g.mousePos))) return 0;
				if (!handler->IsBaseOf<InteractionNode>()) return 0;
				auto interaction = static_cast<InteractionNode*>(handler);
				if (interaction->scissor || interaction->pressedInScissor || !interaction->focused) return 0;
				if (handler->IsBaseOf<Slider>() && static_cast<Slider*>(handler)->blockMoving) return 0;
				if (handler->IsBaseOf<ColorPicker>() && static_cast<ColorPicker*>(handler)->dragging != Parts::None) return 0;
				interaction->LostFocus();
				if (g.uiHandler) return 0;
			}
		}
		if (!focused) SetFocus();
		return 1;
	}

	int32_t ColorPicker::Update() {
		auto& g = *GameBase::instance;
		bool active = true;
		for (Node* node = this; node; node = node->parent.TryGetPointer()) {
			if (!node->enabled || !node->visible) {
				active = false;
				break;
			}
		}
		if (!active || g.uiHandler.TryGetPointer() != this) {
			SetToUIHandler(false);
			LostFocus();
			DragEnd();
			return 0;
		}

		if (dragging != Parts::None && g.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
			if (!focused) SetFocus();
			MousePos2Value();
			if (callbackWhenDragging && colorBak != color) {
				colorBak = color;
				onChanged(color);
			}
			return 0;
		}

		// Releasing a drag inside the control returns to ordinary hover.
		DragEnd();
		if (g.uiHandler.TryGetPointer() == this && MousePosInArea() && PosInScissor(g.mousePos)) {
			if (!focused) SetFocus();
		}
		else {
			SetToUIHandler(false);
			LostFocus();
		}
		return 0;
	}

	void ColorPicker::Draw() {
		if (!layoutValid) return;
		auto& g = *GameBase::instance;
		auto const& cfg = skin->colorPicker.Get(this);
		auto const& t = GetColorPickerTextures();
		background.Draw();

		auto const& ws = worldScale;
		auto quad = [&](GLTexture* tex_, UVRect rect_, XY localPos_, XY localSize_, RGBA8 c_) {
			g.Quad().Draw(tex_, rect_, worldMinXY + localPos_ * ws, 0
				, localSize_ * ws / XY{ (float)rect_.w, (float)rect_.h }, 0, 1.f, c_);
		};
		auto solid = [&](XY localPos_, XY localSize_, RGBA8 c_) {
			quad(t.white, t.white->Rect(), localPos_, localSize_, Premultiply(c_, alpha));
		};
		auto frame = [&](XY localPos_, XY localSize_, float thickness_, RGBA8 c_) {
			if (thickness_ <= 0 || localSize_.x <= thickness_ * 2 || localSize_.y <= thickness_ * 2) return;
			solid(localPos_, { localSize_.x, thickness_ }, c_);
			solid(localPos_ + XY{ 0, localSize_.y - thickness_ }, { localSize_.x, thickness_ }, c_);
			solid(localPos_ + XY{ 0, thickness_ }, { thickness_, localSize_.y - thickness_ * 2 }, c_);
			solid(localPos_ + XY{ localSize_.x - thickness_, thickness_ }, { thickness_, localSize_.y - thickness_ * 2 }, c_);
		};
		auto checker = [&](XY localPos_, XY localSize_) {
			auto cell = std::max(2.f, checkerSize);
			auto cols = (int32_t)std::ceil(localSize_.x / cell);
			auto rows = (int32_t)std::ceil(localSize_.y / cell);
			for (int32_t row = 0; row < rows; ++row) {
				for (int32_t col = 0; col < cols; ++col) {
					auto size_ = XY{ std::min(cell, localSize_.x - col * cell), std::min(cell, localSize_.y - row * cell) };
					if (size_.x <= 0 || size_.y <= 0) continue;
					solid(localPos_ + XY{ col * cell, row * cell }, size_
						, ((row + col) & 1) ? cfg.checkerColor1 : cfg.checkerColor0);
				}
			}
		};

		// Saturation / value square: pure hue, then white and black alpha ramps.
		auto hueColor = FromHSV(hue, 1, 1, 1);
		quad(t.white, t.white->Rect(), svPos, svSize, { hueColor.r, hueColor.g, hueColor.b, 255 });
		quad(t.rampH, t.rampH->Rect(), svPos, svSize, Premultiply(RGBA8_White, alpha));
		quad(t.rampV, t.rampV->Rect(), svPos, svSize, Premultiply(RGBA8_Black, alpha));

		quad(t.hue, t.hue->Rect(), huePos, hueSize, Premultiply(RGBA8_White, alpha));

		if (alphaEnabled) {
			checker(alphaPos, alphaSize);
			quad(t.rampH, t.rampH->Rect(), alphaPos, alphaSize
				, Premultiply({ color.r, color.g, color.b, 255 }, alpha));
		}

		if (previewSize.x > 0 && previewSize.y > 0) {
			checker(previewPos, previewSize);
			solid(previewPos, previewSize, { color.r, color.g, color.b, alphaEnabled ? color.a : (uint8_t)255 });
		}

		frame(svPos, svSize, borderThickness, cfg.borderColor);
		frame(huePos, hueSize, borderThickness, cfg.borderColor);
		if (alphaEnabled) frame(alphaPos, alphaSize, borderThickness, cfg.borderColor);
		if (previewSize.x > 0 && previewSize.y > 0) frame(previewPos, previewSize, borderThickness, cfg.borderColor);

		// Markers.
		auto marker = std::max(4.f, markerSize);
		auto svCenter = svPos + XY{ (float)saturation * svSize.x, (float)value * svSize.y };
		frame(svCenter - XY{ marker * 0.5f + 2.f, marker * 0.5f + 2.f }, { marker + 4.f, marker + 4.f }, 2.f, cfg.markerOutlineColor);
		frame(svCenter - XY{ marker * 0.5f, marker * 0.5f }, { marker, marker }, 2.f, cfg.markerColor);
		auto barMarker = [&](XY barPos_, XY barSize_, double ratio_) {
			auto x = barPos_.x + (float)ratio_ * barSize_.x;
			solid({ x - 3.f, barPos_.y - 2.f }, { 6.f, barSize_.y + 4.f }, cfg.markerOutlineColor);
			solid({ x - 1.5f, barPos_.y - 1.f }, { 3.f, barSize_.y + 2.f }, cfg.markerColor);
		};
		barMarker(huePos, hueSize, hue);
		if (alphaEnabled) barMarker(alphaPos, alphaSize, alphaValue);

		// The dark (disabled) appearance dims the regions instead of tinting them.
		if (cfg.colorplus < 1.f) {
			auto const& p = cfg.paddings;
			solid(p.LeftBottom(), size - p.Total(), { 0, 0, 0, (uint8_t)(255.f * (1.f - cfg.colorplus)) });
		}
	}

}
