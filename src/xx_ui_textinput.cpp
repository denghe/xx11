#pragma once
#include "xx_ui_textinput.h"
#include "xx_string.h"
#include "xx_gamebase.h"

namespace xx {

	namespace {
		bool TextInputCharAllowed(char32_t c) {
			return c >= 32 && !(c >= 0x7f && c < 0xa0) && c <= 0x10ffff
				&& !(c >= 0xd800 && c <= 0xdfff) && c != 0x2028 && c != 0x2029;
		}

		std::u32string TextInputFilter(std::u32string_view txt, size_t limit = 0) {
			std::u32string r;
			for (auto c : txt) {
				if (!TextInputCharAllowed(c)) continue;
				r += c;
				if (limit && r.size() == limit) break;
			}
			return r;
		}

		// Clipboard data may contain malformed UTF-8. Always advance and check bounds.
		std::u32string TextInputDecode(std::string_view txt) {
			std::u32string r;
			for (size_t i = 0; i < txt.size();) {
				auto b = (uint8_t)txt[i++];
				char32_t c = b;
				int32_t n{};
				char32_t min{};
				if (b < 0x80) {}
				else if (b >= 0xc2 && b <= 0xdf) { c = b & 0x1f; n = 1; min = 0x80; }
				else if (b >= 0xe0 && b <= 0xef) { c = b & 0x0f; n = 2; min = 0x800; }
				else if (b >= 0xf0 && b <= 0xf4) { c = b & 0x07; n = 3; min = 0x10000; }
				else continue;
				if (txt.size() - i < (size_t)n) continue;
				bool valid = true;
				for (int32_t j = 0; j < n; ++j) {
					auto t = (uint8_t)txt[i + j];
					if ((t & 0xc0) != 0x80) { valid = false; break; }
					c = (c << 6) | (t & 0x3f);
				}
				if (!valid) continue;
				i += n;
				if (c >= min && TextInputCharAllowed(c)) r += c;
			}
			return r;
		}
	}

	TextInput& TextInput::Init(int32_t z_, XY position_, XY anchor_, XY size_, float fontSize_) {
		assert(typeId == cTypeId);
		assert(children.Empty());
		assert(fontSize_ > 0);
		fontSize = fontSize_;
		InitDerived<TextInput>(z_, position_, anchor_, 1, size_);
		ApplySkin();
		assert(resolvedFont && resolvedFont->fontSize > 0);
		ApplyText();
		return *this;
	}

	TextInput& TextInput::SetText(std::string_view txt_) {
		return SetText(TextInputDecode(txt_));
	}

	TextInput& TextInput::SetText(std::u32string_view txt_) {
		text = TextInputFilter(txt_, maxLength);
		caret = selectionAnchor = text.size();
		ApplyText();
		return *this;
	}

	TextInput& TextInput::SetTextEx(std::string_view txt_) {
		return SetTextEx(TextInputDecode(txt_));
	}

	TextInput& TextInput::SetTextEx(std::u32string_view txt_) {
		auto bak = text;
		SetText(txt_);
		if (bak != text) onChanged(GetText());
		return *this;
	}

	TextInput& TextInput::SetPlaceholder(std::string_view txt_) {
		return SetPlaceholder(TextInputDecode(txt_));
	}

	TextInput& TextInput::SetPlaceholder(std::u32string_view txt_) {
		placeholder = TextInputFilter(txt_);
		return *this;
	}

	std::string TextInput::GetText() const { return StringU32ToU8(text); }
	std::u32string const& TextInput::GetText32() const { return text; }
	size_t TextInput::GetMaxLength() const { return maxLength; }
	size_t TextInput::GetCaretPosition() const { return caret; }

	TextInput& TextInput::SetFont(Shared<BMFont> bmf_) {
		assert(!bmf_ || bmf_->fontSize > 0);
		bmf = std::move(bmf_);
		ApplySkin();
		ApplyText();
		return *this;
	}

	TextInput& TextInput::SetFontSize(float fontSize_) {
		assert(fontSize_ > 0);
		fontSize = fontSize_;
		ApplyText();
		return *this;
	}

	TextInput& TextInput::SetMaxLength(size_t maxLength_) {
		maxLength = maxLength_;
		if (maxLength && text.size() > maxLength) text.resize(maxLength);
		caret = std::min(caret, text.size());
		selectionAnchor = std::min(selectionAnchor, text.size());
		ApplyText();
		return *this;
	}

	TextInput& TextInput::SetCaretPosition(size_t position_, bool selecting_) {
		caret = std::min(position_, text.size());
		if (!selecting_) selectionAnchor = caret;
		blinkTime = GameBase::instance->time;
		EnsureCaretVisible();
		return *this;
	}

	TextInput& TextInput::SetSelection(size_t anchor_, size_t caret_) {
		selectionAnchor = std::min(anchor_, text.size());
		return SetCaretPosition(caret_, true);
	}

	TextInput& TextInput::SelectAll() { return SetSelection(0, text.size()); }

	void TextInput::ApplyText() {
		advances.clear();
		advances.push_back(0.f);
		auto s = resolvedFont ? fontSize / resolvedFont->fontSize : 1.f;
		for (auto c : text) {
			auto r = resolvedFont ? resolvedFont->Get(c) : nullptr;
			advances.push_back(advances.back() + (r ? r->xadvance * s : fontSize));
		}
		blinkTime = GameBase::instance->time;
		EnsureCaretVisible();
	}

	void TextInput::EnsureCaretVisible() {
		auto width = std::max(0.f, size.x - skin->textInput.Get(this).paddings.LeftRight());
		auto x = advances[caret];
		scrollX = std::clamp(scrollX, 0.f, std::max(0.f, advances.back() + 2.f - width));
		if (x < scrollX) scrollX = x;
		else if (x + 2.f > scrollX + width) scrollX = std::max(0.f, x + 2.f - width);
	}

	void TextInput::ApplySkin() {
		auto const& cfg = skin->textInput.Get(this);
		auto font = bmf ? bmf : cfg.font ? cfg.font : skin->font;
		if (resolvedFont != font) {
			assert(!font || font->fontSize > 0);
			resolvedFont = std::move(font);
			ApplyText();
		}
		else EnsureCaretVisible();
	}

	bool TextInput::CanInput() const {
		if (!parent) return false;
		for (auto n = (Node const*)this; n; n = n->parent.TryGetPointer()) {
			if (!n->enabled || !n->visible) return false;
			if (n->parent.h && !n->parent) return false;
			if (auto p = n->parent.TryGetPointer()) {
				auto i = n->indexAtParentChildren;
				if (i < 0 || i >= p->children.len || p->children[i].pointer != n) return false;
			}
		}
		return true;
	}

	void TextInput::SetFocus() {
		if (!CanInput()) return;
		auto& g = *GameBase::instance;
		if (g.uiKeyboardHandler.TryGetPointer() == this) return;
		auto self = SharedFromThis(this);
		g.SetUIKeyboardHandler(WeakFromThis((MouseEventHandlerNode*)this));
		if (g.GetUIKeyboardHandler().pointer != this) return;
		focused = true;
		blinkTime = g.time;
		FillTrans();
		TryRegisterAutoUpdate();
		skin->OnFocus(this);
		onFocus();
	}

	void TextInput::LostFocus() {
		auto& g = *GameBase::instance;
		if (g.uiKeyboardHandler.TryGetPointer() == this) {
			g.SetUIKeyboardHandler({});
			return;
		}
		focused = dragging = false;
		modifiers = 0;
		SetToUIHandler(false);
		FillTrans();
	}

	void TextInput::OnKeyboardFocusLost() { LostFocus(); }

	void TextInput::ReplaceSelection(std::u32string_view txt_) {
		auto first = std::min(caret, selectionAnchor), last = std::max(caret, selectionAnchor);
		auto inserted = TextInputFilter(txt_);
		if (maxLength) inserted.resize(std::min(inserted.size(), maxLength - (text.size() - (last - first))));
		if (first == last && inserted.empty()) return;
		auto bak = text;
		text.replace(first, last - first, inserted);
		caret = selectionAnchor = first + inserted.size();
		ApplyText();
		if (bak != text) onChanged(GetText());
	}

	void TextInput::OnChar(char32_t c_) {
		if (!focused || !CanInput() || readOnly || !TextInputCharAllowed(c_)) return;
		ReplaceSelection(std::u32string_view(&c_, 1));
	}

	int32_t TextInput::OnKey(int32_t key_, int32_t action_, int32_t mods_) {
		if (!focused || !CanInput()) return 0;
		modifiers = mods_;
		if (action_ == GLFW_RELEASE) return 1;
		bool shift = (mods_ & GLFW_MOD_SHIFT) != 0;
#ifdef __APPLE__
		bool command = (mods_ & GLFW_MOD_SUPER) != 0;
#else
		bool command = (mods_ & GLFW_MOD_CONTROL) != 0;
#endif
		auto& g = *GameBase::instance;
		if (command && key_ == GLFW_KEY_A) SelectAll();
		else if (command && (key_ == GLFW_KEY_C || key_ == GLFW_KEY_X)) {
			auto first = std::min(caret, selectionAnchor), last = std::max(caret, selectionAnchor);
			if (first != last && g.wnd) {
				auto s = StringU32ToU8(std::u32string_view(text).substr(first, last - first));
				if (g.wnd->SetClipboardText(s) && key_ == GLFW_KEY_X && !readOnly) ReplaceSelection({});
			}
		}
		else if (command && key_ == GLFW_KEY_V) {
			if (!readOnly && g.wnd) {
				auto decoded = TextInputDecode(g.wnd->GetClipboardText());
				if (!decoded.empty()) ReplaceSelection(decoded);
			}
		}
		else if (key_ == GLFW_KEY_LEFT) {
			SetCaretPosition(!shift && caret != selectionAnchor ? std::min(caret, selectionAnchor) : (caret ? caret - 1 : 0), shift);
		}
		else if (key_ == GLFW_KEY_RIGHT) {
			SetCaretPosition(!shift && caret != selectionAnchor ? std::max(caret, selectionAnchor) : std::min(caret + 1, text.size()), shift);
		}
		else if (key_ == GLFW_KEY_HOME) SetCaretPosition(0, shift);
		else if (key_ == GLFW_KEY_END) SetCaretPosition(text.size(), shift);
		else if ((key_ == GLFW_KEY_BACKSPACE || key_ == GLFW_KEY_DELETE) && !readOnly) {
			if (caret == selectionAnchor) {
				if (key_ == GLFW_KEY_BACKSPACE && caret) selectionAnchor = caret - 1;
				else if (key_ == GLFW_KEY_DELETE && caret < text.size()) selectionAnchor = caret + 1;
			}
			ReplaceSelection({});
		}
		else if ((key_ == GLFW_KEY_ENTER || key_ == GLFW_KEY_KP_ENTER) && action_ == GLFW_PRESS) onSubmit(GetText());
		else if (key_ == GLFW_KEY_ESCAPE) LostFocus();
		return 1;
	}

	size_t TextInput::MousePosToCaret() {
		auto x = ToLocalPos(GameBase::instance->mousePos).x - skin->textInput.Get(this).paddings.left + scrollX;
		for (size_t i = 0; i < text.size(); ++i) {
			if (x < (advances[i] + advances[i + 1]) * 0.5f) return i;
		}
		return text.size();
	}

	int32_t TextInput::OnMouseDown(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || !CanInput()) return 0;
		auto& g = *GameBase::instance;
		if (worldScale.x <= 0 || worldScale.y <= 0) return 0;
		if (auto handler = g.uiHandler.Lock(); handler && handler.pointer != this) {
			for (int32_t i = 0; i <= GLFW_MOUSE_BUTTON_LAST; ++i) {
				if (g.mouse[i]) return 1;
			}
			if (handler->IsBaseOf<InteractionNode>()) static_cast<InteractionNode*>(handler.pointer)->LostFocus();
			else if (handler.pointer != scissor.TryGetPointer()) return 1;
		}
		SetFocus();
		if (GameBase::instance->GetUIKeyboardHandler().pointer != this) return 1;
		auto& keys = GameBase::instance->keyboard;
		SetCaretPosition(MousePosToCaret(), (modifiers & GLFW_MOD_SHIFT)
			|| keys[GLFW_KEY_LEFT_SHIFT] || keys[GLFW_KEY_RIGHT_SHIFT]);
		dragging = true;
		SetToUIHandler(true);
		return 1;
	}

	int32_t TextInput::OnMouseUp(int32_t btnId_) {
		if (btnId_ != GLFW_MOUSE_BUTTON_LEFT || !dragging) return 0;
		if (GameBase::instance->GetUIKeyboardHandler().pointer == this) SetCaretPosition(MousePosToCaret(), true);
		dragging = false;
		SetToUIHandler(false);
		return 1;
	}

	int32_t TextInput::OnMouseMove() {
		if (!CanInput()) return 0;
		auto& g = *GameBase::instance;
		if (g.uiHandler.TryGetPointer() != this) {
			for (int32_t i = 0; i <= GLFW_MOUSE_BUTTON_LAST; ++i) {
				if (g.mouse[i]) return 0;
			}
		}
		return 1;
	}

	int32_t TextInput::Update() {
		auto& g = *GameBase::instance;
		if (g.GetUIKeyboardHandler().pointer != this) {
			dragging = false;
			SetToUIHandler(false);
			return 1;
		}
		if (dragging) {
			if (!g.mouse[GLFW_MOUSE_BUTTON_LEFT] || g.uiHandler.TryGetPointer() != this) {
				dragging = false;
				SetToUIHandler(false);
			}
			else SetCaretPosition(MousePosToCaret(), true);
		}
		return 0;
	}

	void TextInput::Draw() {
		auto& g = *GameBase::instance;
		auto const& cfg = skin->textInput.Get(this);
		auto const& bg = cfg.background;
		background.frame = bg.frame;
		background.center = bg.center;
		background.texScale = bg.textureScale;
		background.pos = worldMinXY;
		background.size = size;
		background.scale = worldScale;
		background.anchor = 0;
		background.color = bg.color;
		background.color.a = (uint8_t)(bg.color.a * alpha);
		background.colorplus = cfg.colorplus;
		background.Update();
		background.Draw();
		EnsureCaretVisible();
		auto const& p = cfg.paddings;
		auto contentSize = size - p.Total();
		if (!resolvedFont || contentSize.x <= 0 || contentSize.y <= 0 || worldScale.x <= 0 || worldScale.y <= 0) return;
		auto min = worldMinXY + p.LeftBottom() * worldScale;
		auto max = min + contentSize * worldScale;
		g.ShaderEnd();
		auto context = DX11GetContext();
		if (!context) return;
		Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterizer;
		context->RSGetState(&rasterizer);
		D3D11_RASTERIZER_DESC rasterDesc{};
		if (rasterizer) rasterizer->GetDesc(&rasterDesc);
		std::array<D3D11_RECT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> oldClips{};
		UINT numClips = (UINT)oldClips.size();
		context->RSGetScissorRects(&numClips, oldClips.data());
		D3D11_VIEWPORT viewport{};
		UINT numViewports = 1;
		context->RSGetViewports(&numViewports, &viewport);
		if (!numViewports || g.windowSize.x <= 0 || g.windowSize.y <= 0) return;
		auto sx = viewport.Width / g.windowSize.x, sy = viewport.Height / g.windowSize.y;
		auto y1 = viewport.TopLeftY + (g.windowSize.y * 0.5f - min.y * g.flipY) * sy;
		auto y2 = viewport.TopLeftY + (g.windowSize.y * 0.5f - max.y * g.flipY) * sy;
		D3D11_RECT clip{
			(LONG)ceilf(viewport.TopLeftX + (min.x + g.windowSize.x * 0.5f) * sx),
			(LONG)ceilf(std::min(y1, y2)),
			(LONG)floorf(viewport.TopLeftX + (max.x + g.windowSize.x * 0.5f) * sx),
			(LONG)floorf(std::max(y1, y2))
		};
		if (rasterDesc.ScissorEnable && numClips) {
			clip.left = std::max(clip.left, oldClips[0].left);
			clip.top = std::max(clip.top, oldClips[0].top);
			clip.right = std::min(clip.right, oldClips[0].right);
			clip.bottom = std::min(clip.bottom, oldClips[0].bottom);
		}
		DX11SetScissorEnabled(true);
		DX11SetScissorRect(clip.left, clip.top, clip.right - clip.left, clip.bottom - clip.top);
		auto s = fontSize / resolvedFont->fontSize;
		auto lineHeight = resolvedFont->lineHeight * s;
		auto origin = min + XY{ -scrollX, (contentSize.y - lineHeight) * 0.5f } * worldScale;
		auto tint = [&](RGBA8 skinColor, RGBA8 localColor) -> RGBA8 {
			return { (uint8_t)(skinColor.r * localColor.r / 255), (uint8_t)(skinColor.g * localColor.g / 255),
				(uint8_t)(skinColor.b * localColor.b / 255), (uint8_t)(skinColor.a * localColor.a / 255 * alpha) };
		};
		auto drawRect = [&](float x, float width, RGBA8 c) {
			g.Quad().Draw(g.embed.png_white, { 0, 0, 1, 1 }, origin + XY{ x, 0 } * worldScale, 0,
				XY{ width, lineHeight } * worldScale, 0, cfg.colorplus, c);
		};
		if (focused && caret != selectionAnchor) {
			auto first = std::min(caret, selectionAnchor), last = std::max(caret, selectionAnchor);
			drawRect(advances[first], advances[last] - advances[first], tint(cfg.selectionColor, selectionColor));
		}
		auto c = text.empty() ? tint(cfg.placeholderColor, placeholderColor) : tint(cfg.textColor, color);
		float px{};
		for (auto ch : text.empty() ? placeholder : text) {
			if (auto r = resolvedFont->Get(ch)) {
				if (r->width && r->height) {
					auto pos = origin + XY{ px + r->xoffset * s, lineHeight - (r->yoffset + r->height) * s } * worldScale;
					g.Quad().Draw(r->texId, { r->x, r->y, r->width, r->height }, pos, 0, worldScale * s, 0, cfg.colorplus, c);
				}
				px += r->xadvance * s;
			}
			else px += fontSize;
		}
		if (focused && fmodf(g.time - blinkTime, 1.f) < 0.5f) drawRect(advances[caret], 2.f, tint(cfg.caretColor, caretColor));
		g.ShaderEnd();
		DX11SetScissorEnabled(rasterDesc.ScissorEnable != FALSE);
		context->RSSetState(rasterizer.Get());
		context->RSSetScissorRects(numClips, oldClips.data());
	}
}
