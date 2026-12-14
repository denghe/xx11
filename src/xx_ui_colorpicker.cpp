#pragma once
#include "xx_ui_colorpicker.h"
#include "xx_ui_utils.h"
#include "xx_gamebase.h"
#include "xx_glfw.h"

namespace xx {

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

	ColorPicker& ColorPicker::Init(int64_t z_, XY position_, XY anchor_, XY size_
		, RGBA8 color_, bool alphaEnabled_, ColorPickerDefaults const& defaults_) {
		return BeginInit(z_, position_, anchor_, size_, color_, alphaEnabled_).SetDefaults(defaults_).Commit();
	}

	ColorPicker& ColorPicker::BeginInit(int64_t z_, XY position_, XY anchor_, XY size_
		, RGBA8 color_, bool alphaEnabled_) {
		assert(children.Empty());
		assert(typeId == cTypeId);
		assert(size_.x > 0 && size_.y > 0);
		z = z_;
		position = position_;
		anchor = anchor_;
		size = size_;
		alphaEnabled = alphaEnabled_;
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		focused = false;
		dragging = Parts::None;

		hue = saturation = 0;
		SetColor(color_);

		auto& label = *Make<Label>();
		label.z = z + 1;
		label.txt.fontSize = fontSize;
		label.anchor = { .5f, 0 };
		label.txt.color = RGBA8_White;
		labelText.clear();
		return *this;
	}

	ColorPicker& ColorPicker::SetDefaults(ColorPickerDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		background.Set(cfg.background, cfg.colorplus);
		paddings = cfg.paddings;
		borderColor = cfg.borderColor;
		markerColor = cfg.markerColor;
		markerOutlineColor = cfg.markerOutlineColor;
		checkerColor0 = cfg.checkerColor0;
		checkerColor1 = cfg.checkerColor1;
		auto& label = RefHexText();
		label.txt.color = cfg.textColor;
		label.txt.bmf = cfg.font ? cfg.font : GameBase::instance->uiDefaults.font;
		label.txt.colorplus = cfg.colorplus;
		return *this;
	}

	ColorPicker& ColorPicker::Commit() {
		auto& label = RefHexText();
		if (!label.txt.bmf) {
			label.Clear();
			labelText.clear();
		}
		label.RebuildGlyphs();
		FillTransRecursive();
		return *this;
	}

	ColorPicker& ColorPicker::SetColorplus(float v) {
		background.s9.colorplus = RefHexText().txt.colorplus = v;
		return *this;
	}

	void ColorPicker::ApplyLayout() {
		if (children.Empty()) return;
		ApplyUIState(*this, lastState, GetState());
		// alphaEnabled can also be changed directly between layout passes.
		if (!alphaEnabled) {
			alphaValue = 1;
			color.a = colorBak.a = 255;
		}
		Layout();
	}

	ColorPicker& ColorPicker::SetColor(RGBA8 color_) {
		if (!alphaEnabled) color_.a = 255;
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
		auto previous = color;
		SetColor(color_);
		FillTransRecursive();
		NotifyChanged(previous);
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
		auto previous = color;
		SetHSV(h_, s_, v_, a_);
		FillTransRecursive();
		NotifyChanged(previous);
		return *this;
	}

	void ColorPicker::SyncColor() {
		if (!alphaEnabled) alphaValue = 1;
		color = FromHSV(hue, saturation, value, alphaValue);
	}

	void ColorPicker::NotifyChanged(RGBA8 previous) {
		colorBak = color;
		if (previous != color && onChanged) onChanged(color);
	}

	ColorPicker::Parts ColorPicker::HitTest(XY localPos_) const {
		if (PosInRect(svPos, svSize, localPos_)) return Parts::SV;
		if (PosInRect(huePos, hueSize, localPos_)) return Parts::Hue;
		if (alphaEnabled && PosInRect(alphaPos, alphaSize, localPos_)) return Parts::Alpha;
		return Parts::None;
	}

	float ColorPicker::HexHeight() const {
		if (!showHexText || previewWidth <= 0) return 0;
		return children.Empty() ? fontSize : static_cast<Label const&>(*children[0]).txt.fontSize;
	}

	bool ColorPicker::CanShowHex() const {
		return visible && layoutValid && HexHeight() > 0 && static_cast<Label const&>(*children[0]).txt.bmf;
	}

	XY ColorPicker::GetMinSize() const {
		auto textHeight = HexHeight();
		return paddings.Total() + XY{
			1.f + (previewWidth > 0 ? previewWidth + gap : 0.f),
			1.f + (barHeight + gap) * (alphaEnabled ? 2.f : 1.f)
				+ (textHeight > 0 ? textHeight + gap * .5f : 0.f)
		};
	}

	void ColorPicker::Layout() {
		auto contentPos = paddings.LeftBottom();
		auto contentSize = size - paddings.Total();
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

		auto textHeight = HexHeight();
		auto textGap = textHeight > 0 ? gap * 0.5f : 0.f;
		previewSize = { previewW, std::max(0.f, svSize.y - textHeight - textGap) };
		previewPos = { svPos.x + svSize.x + gap, svPos.y + textHeight + textGap };
		textPos = { previewPos.x + previewW * 0.5f, svPos.y };

		auto min = GetMinSize();
		layoutValid = size.x >= min.x && size.y >= min.y && barHeight > 0;
		auto& label = RefHexText();
		label.position = textPos;
		auto show = CanShowHex();
		if (auto input = editor.Lock()) {
			if (!show || !enabled) input->LostFocus();
			else {
				input->position = textPos;
				input->size = { previewW, textHeight };
			}
		}
		label.visible = show && !editor;
		UpdateHexText();
	}

	void ColorPicker::TransUpdate() {
		MouseEventHandlerNode::TransUpdate();
		background.worldMinXY = worldMinXY;
		background.size = size;
		background.worldScale = worldScale;
		background.alpha = alpha;
		background.TransUpdate();
	}

	bool ColorPicker::UpdateHexText() {
		auto& label = RefHexText();
		if (!label.visible || !label.txt.bmf) return false;
		auto txt = GetColorText();
		if (txt == labelText) return false;
		labelText = std::move(txt);
		label.AssignText(labelText);
		label.RebuildGlyphs();
		return true;
	}

	// Keep the lightweight Label until editing starts. TextInput provides selection,
	// clipboard shortcuts and keyboard focus without changing RefHexText().
	struct ColorPicker::HexEditor final : TextInput {
		void OnKeyboardFocusLost() override {
			TextInput::OnKeyboardFocusLost();
			if (auto picker = parent.Lock().As<ColorPicker>()) {
				picker->editor.Reset();
				SwapRemove();
				auto& label = picker->RefHexText();
				label.visible = picker->CanShowHex();
				if (picker->UpdateHexText()) label.FillTrans();
			}
		}

		void Submit(std::string_view text) {
			auto picker = parent.Lock().As<ColorPicker>();
			if (!picker) return;
			if (text.starts_with('#')) text.remove_prefix(1);
			uint32_t rgba{};
			auto end = text.data() + text.size();
			auto result = std::from_chars(text.data(), end, rgba, 16);
			if ((text.size() != 6 && text.size() != 8) || result.ec != std::errc{} || result.ptr != end) {
				color = { 255, 100, 100, 255 };
				SelectAll();
				return;
			}
			if (text.size() == 6) rgba = (rgba << 8) | picker->color.a;
			LostFocus();
			picker->SetColorEx({ (uint8_t)(rgba >> 24), (uint8_t)(rgba >> 16), (uint8_t)(rgba >> 8), (uint8_t)rgba });
		}
	};

	void ColorPicker::EditHex() {
		auto& label = RefHexText();
		auto input = Make<HexEditor>();
		TextInputDefaults cfg;
		cfg.font = label.txt.bmf;
		cfg.textColor = label.txt.color;
		input->alpha = label.alpha;
		input->Init(label.z, textPos, { .5f, 0 }, { previewWidth, HexHeight() }, label.txt.fontSize, cfg);
		input->SetText(ToHex(color, alphaEnabled)).SelectAll();
		input->onChanged = [p = input.pointer, normal = label.txt.color](auto const&) { p->color = normal; };
		input->onSubmit = [p = input.pointer](auto const& text) { p->Submit(text); };
		input->SetFocus();
		if (!input->focused) {
			if (input->parent) input->SwapRemove();
			return;
		}
		editor = input;
		label.visible = false;
	}

	void ColorPicker::MousePos2Value() {
		if (!layoutValid) return;
		auto p = ToLocalPos(GameBase::instance->mousePos);
		auto ratioX = [&](XY pos_, XY size_) {
			return size_.x > 0 ? Clamp01((p.x - pos_.x) / size_.x) : 0;
		};
		auto ratioY = [&](XY pos_, XY size_) {
			return size_.y > 0 ? Clamp01((p.y - pos_.y) / size_.y) : 0;
		};
		switch (dragging) {
		case Parts::SV: {
			auto s = ratioX(svPos, svSize), v = ratioY(svPos, svSize);
			if (saturation == s && value == v) return;
			saturation = s;
			value = v;
			break;
		}
		case Parts::Hue: {
			auto h = ratioX(huePos, hueSize);
			if (hue == h) return;
			hue = h;
			break;
		}
		case Parts::Alpha: {
			auto a = ratioX(alphaPos, alphaSize);
			if (!alphaEnabled || alphaValue == a) return;
			alphaValue = a;
			break;
		}
		default:
			return;
		}
		// Draw reads HSV directly. Only changed text needs new glyphs and bounds.
		auto previous = color;
		SyncColor();
		if (previous != color && UpdateHexText()) RefHexText().FillTrans();
	}

	void ColorPicker::DragEnd() {
		if (dragging == Parts::None) return;
		dragging = Parts::None;
		NotifyChanged(colorBak);
	}

	void ColorPicker::SetFocus() {
		TryRegisterAutoUpdate();
		InteractionNode::SetFocus();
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
			auto interaction = static_cast<InteractionNode*>(handler);
			if (!interaction->CanYieldFocus()) return 1;
			interaction->LostFocus();
			if (g.uiHandler) return 1;
		}
		auto pos = ToLocalPos(g.mousePos);
		auto part = HitTest(pos);
		if (RefHexText().visible && PosInRect({ previewPos.x, textPos.y }, { previewWidth, HexHeight() }, pos)) {
			EditHex();
			return 1;
		}
		if (part == Parts::None) return 1;    // inside the control, but not on a region
		if (!focused) SetFocus();
		else SetToUIHandler(true);
		dragging = part;
		colorBak = color;
		MousePos2Value();
		return 1;
	}

	int32_t ColorPicker::OnMouseUp(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || dragging == Parts::None) return 0;
		// Move and release may both arrive before the next Update.
		MousePos2Value();
		DragEnd();
		return 1;
	}

	int32_t ColorPicker::OnMouseMove() {
		if (!enabled || !visible || !layoutValid) return 0;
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
				if (interaction->scissor || !interaction->focused || !interaction->CanYieldFocus()) return 0;
				interaction->LostFocus();
				if (g.uiHandler) return 0;
			}
		}
		if (!focused) SetFocus();
		return 1;
	}

	int32_t ColorPicker::Update() {
		auto& g = *GameBase::instance;
		if (!layoutValid || !g.IsUIInputAllowed(this) || g.uiHandler.TryGetPointer() != this) {
			SetToUIHandler(false);
			LostFocus();
			DragEnd();
			return !focused && dragging == Parts::None;
		}

		if (dragging != Parts::None && g.mouse[GLFW_MOUSE_BUTTON_LEFT]) {
			if (!focused) SetFocus();
			MousePos2Value();
			if (callbackWhenDragging) NotifyChanged(colorBak);
			return 0;
		}

		// Releasing a drag inside the control returns to ordinary hover.
		DragEnd();
		if (dragging != Parts::None) return 0;
		if (g.uiHandler.TryGetPointer() == this && MousePosInArea() && PosInScissor(g.mousePos)) {
			if (!focused) SetFocus();
		}
		else {
			SetToUIHandler(false);
			LostFocus();
		}
		return !focused && dragging == Parts::None;
	}

	void ColorPicker::Draw() {
		if (!layoutValid) return;
		auto& g = *GameBase::instance;
		auto const& t = g.uiColorPickerFrames;
		background.Draw();

		auto const& ws = worldScale;
		auto quad = [&](Frame const& frame_, XY localPos_, XY localSize_, RGBA8 c_) {
			g.Quad().Draw(frame_.tex, frame_.uvRect, worldMinXY + localPos_ * ws, 0
				, localSize_ * ws / frame_.Size(), 0, 1.f, c_);
		};
		auto solid = [&](XY localPos_, XY localSize_, RGBA8 c_) {
			quad(t.white, localPos_, localSize_, Premultiply(c_, alpha));
		};
		auto frame = [&](XY localPos_, XY localSize_, float thickness_, RGBA8 c_) {
			if (thickness_ <= 0 || localSize_.x <= thickness_ * 2 || localSize_.y <= thickness_ * 2) return;
			solid(localPos_, { localSize_.x, thickness_ }, c_);
			solid(localPos_ + XY{ 0, localSize_.y - thickness_ }, { localSize_.x, thickness_ }, c_);
			solid(localPos_ + XY{ 0, thickness_ }, { thickness_, localSize_.y - thickness_ * 2 }, c_);
			solid(localPos_ + XY{ localSize_.x - thickness_, thickness_ }, { thickness_, localSize_.y - thickness_ * 2 }, c_);
		};
		auto checker = [&](XY pos, XY area) {
			t.DrawChecker(worldMinXY + pos * ws, area, ws, checkerSize, checkerColor0, checkerColor1, alpha);
		};

		// Saturation increases left to right: white, then a hue ramp, then black vertically.
		auto hueColor = FromHSV(hue, 1, 1, 1);
		quad(t.white, svPos, svSize, Premultiply(RGBA8_White, alpha));
		quad(t.rampH, svPos, svSize, Premultiply(hueColor, alpha));
		quad(t.rampV, svPos, svSize, Premultiply(RGBA8_Black, alpha));

		quad(t.hue, huePos, hueSize, Premultiply(RGBA8_White, alpha));

		if (alphaEnabled) {
			checker(alphaPos, alphaSize);
			quad(t.rampH, alphaPos, alphaSize
				, Premultiply({ color.r, color.g, color.b, 255 }, alpha));
		}

		if (previewSize.x > 0 && previewSize.y > 0) {
			checker(previewPos, previewSize);
			solid(previewPos, previewSize, color);
		}

		frame(svPos, svSize, borderThickness, borderColor);
		frame(huePos, hueSize, borderThickness, borderColor);
		if (alphaEnabled) frame(alphaPos, alphaSize, borderThickness, borderColor);
		if (previewSize.x > 0 && previewSize.y > 0) frame(previewPos, previewSize, borderThickness, borderColor);

		// Markers.
		auto marker = std::max(4.f, markerSize);
		auto svCenter = svPos + XY{ (float)saturation * svSize.x, (float)value * svSize.y };
		frame(svCenter - XY{ marker * 0.5f + 2.f, marker * 0.5f + 2.f }, { marker + 4.f, marker + 4.f }, 2.f, markerOutlineColor);
		frame(svCenter - XY{ marker * 0.5f, marker * 0.5f }, { marker, marker }, 2.f, markerColor);
		auto barMarker = [&](XY barPos_, XY barSize_, double ratio_) {
			auto x = barPos_.x + (float)ratio_ * barSize_.x;
			solid({ x - 3.f, barPos_.y - 2.f }, { 6.f, barSize_.y + 4.f }, markerOutlineColor);
			solid({ x - 1.5f, barPos_.y - 1.f }, { 3.f, barSize_.y + 2.f }, markerColor);
		};
		barMarker(huePos, hueSize, hue);
		if (alphaEnabled) barMarker(alphaPos, alphaSize, alphaValue);

		// The dark (disabled) appearance dims the regions instead of tinting them.
		if (auto brightness = background.s9.colorplus; brightness < 1.f) {
			solid(paddings.LeftBottom(), size - paddings.Total(), { 0, 0, 0, (uint8_t)(255.f * (1.f - brightness)) });
		}
	}

}
