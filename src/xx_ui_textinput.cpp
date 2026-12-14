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

		size_t TextInputUtf8Length(char32_t c) {
			return c <= 0x7f ? 1 : c <= 0x7ff ? 2 : c <= 0xffff ? 3 : 4;
		}

		// Replace prefix boundaries, then shift the unchanged suffix by its delta.
		// At the end of the text this touches only the inserted/deleted entries.
		template<typename T>
		void TextInputReplaceOffsets(std::vector<T>& offsets, size_t first, size_t last, std::vector<T> const& inserted) {
			auto base = offsets[first], oldEnd = offsets[last], newEnd = base + inserted.back();
			if (last - first != inserted.size() - 1) {
				offsets.erase(offsets.begin() + first + 1, offsets.begin() + last + 1);
				offsets.insert(offsets.begin() + first + 1, inserted.begin() + 1, inserted.end());
			}
			for (size_t i = 1; i < inserted.size(); ++i) offsets[first + i] = base + inserted[i];
			if (newEnd != oldEnd) {
				for (auto p = offsets.data() + first + inserted.size(), end = offsets.data() + offsets.size(); p != end; ++p) {
					*p = *p - oldEnd + newEnd;
				}
			}
		}

		bool TextInputClipQuad(Shader_QuadData& q, XY min, XY max) {
			auto fullSize = XY{ (float)q.texRect.w, (float)q.texRect.h } * q.scale;
			auto left = std::max(q.pos.x, min.x), bottom = std::max(q.pos.y, min.y);
			auto right = std::min(q.pos.x + fullSize.x, max.x), top = std::min(q.pos.y + fullSize.y, max.y);
			if (right <= left || top <= bottom) return false;
			if (left == q.pos.x && bottom == q.pos.y
				&& right == q.pos.x + fullSize.x && top == q.pos.y + fullSize.y) return true;
			auto clippedSize = XY{ right - left, top - bottom };
			// Atlas V runs downwards, while local Y runs upwards.
			// Round UV edges outwards to retain even sub-texel visible fragments.
			auto x0 = std::clamp((int32_t)std::floor((left - q.pos.x) / q.scale.x), 0, (int32_t)q.texRect.w - 1);
			auto x1 = std::clamp((int32_t)std::ceil((right - q.pos.x) / q.scale.x), x0 + 1, (int32_t)q.texRect.w);
			auto y0 = std::clamp((int32_t)std::floor((q.pos.y + fullSize.y - top) / q.scale.y), 0, (int32_t)q.texRect.h - 1);
			auto y1 = std::clamp((int32_t)std::ceil((q.pos.y + fullSize.y - bottom) / q.scale.y), y0 + 1, (int32_t)q.texRect.h);
			q.texRect = { (uint16_t)(q.texRect.x + x0), (uint16_t)(q.texRect.y + y0),
				(uint16_t)(x1 - x0), (uint16_t)(y1 - y0) };
			q.pos = { left, bottom };
			q.scale = clippedSize / XY{ (float)q.texRect.w, (float)q.texRect.h };
			return true;
		}
	}

	TextInput& TextInput::Init(int64_t z_, XY position_, XY anchor_, XY size_, float fontSize_,
		TextInputDefaults const& defaults_) {
		return BeginInit(z_, position_, anchor_, size_, fontSize_).SetDefaults(defaults_).Commit();
	}

	TextInput& TextInput::BeginInit(int64_t z_, XY position_, XY anchor_, XY size_, float fontSize_) {
		assert(typeId == cTypeId);
		assert(fontSize_ > 0);
		z = z_;
		position = position_;
		anchor = anchor_;
		size = size_;
		onStateChanged = nullptr;
		lastState = UIState::Unknown;
		if (fontSize != fontSize_) metricsDirty = true;
		fontSize = fontSize_;
		return *this;
	}

	TextInput& TextInput::SetDefaults(TextInputDefaults const& cfg) {
		onStateChanged = cfg.onStateChanged;
		lastState = UIState::Unknown;
		background.Set(cfg.background, cfg.colorplus);
		paddings = cfg.paddings;
		color = cfg.textColor;
		placeholderColor = cfg.placeholderColor;
		caretColor = cfg.caretColor;
		selectionColor = cfg.selectionColor;
		auto const& font = cfg.font ? cfg.font : GameBase::instance->uiDefaults.font;
		assert(!font || font->fontSize > 0);
		if (!bmf && defaultFont != font) metricsDirty = true;
		defaultFont = font;
		return *this;
	}

	TextInput& TextInput::Commit() {
		FillTransRecursive();
		return *this;
	}

	TextInput& TextInput::SetColorplus(float v) {
		background.s9.colorplus = v;
		return *this;
	}

	void TextInput::ApplyLayout() {
		ApplyUIState(*this, lastState, GetState());
		if (metricsDirty) ApplyText();
		else EnsureCaretVisible();
	}

	TextInput& TextInput::SetText(std::string_view txt_) {
		return SetText(TextInputDecode(txt_));
	}

	TextInput& TextInput::SetText(std::u32string_view txt_) {
		AssignText(TextInputFilter(txt_, maxLength));
		return *this;
	}

	TextInput& TextInput::SetTextEx(std::string_view txt_) {
		return SetTextEx(TextInputDecode(txt_));
	}

	TextInput& TextInput::SetTextEx(std::u32string_view txt_) {
		auto filtered = TextInputFilter(txt_, maxLength);
		auto changed = filtered != text;
		AssignText(std::move(filtered));
		if (changed) NotifyChanged();
		return *this;
	}

	TextInput& TextInput::SetPlaceholder(std::string_view txt_) {
		return SetPlaceholder(TextInputDecode(txt_));
	}

	TextInput& TextInput::SetPlaceholder(std::u32string_view txt_) {
		placeholder = TextInputFilter(txt_);
		if (text.empty()) ApplyText();
		return *this;
	}

	std::string TextInput::GetText() const { return *text8; }
	std::u32string const& TextInput::GetText32() const { return text; }
	size_t TextInput::GetMaxLength() const { return maxLength; }
	size_t TextInput::GetCaretPosition() const { return caret; }

	TextInput& TextInput::SetFont(Shared<BMFont> bmf_) {
		assert(!bmf_ || bmf_->fontSize > 0);
		bmf = std::move(bmf_);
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
		if (maxLength && text.size() > maxLength) ReplaceText(maxLength, text.size(), {});
		return *this;
	}

	TextInput& TextInput::SetCaretPosition(size_t position_, bool selecting_) {
		caret = std::min(position_, text.size());
		if (!selecting_) selectionAnchor = caret;
		blinkTime = GameBase::instance->time;
		EnsureCaretVisible();
		contentDirty = true;
		return *this;
	}

	TextInput& TextInput::SetSelection(size_t anchor_, size_t caret_) {
		selectionAnchor = std::min(anchor_, text.size());
		return SetCaretPosition(caret_, true);
	}

	TextInput& TextInput::SelectAll() { return SetSelection(0, text.size()); }

	void TextInput::AssignText(std::u32string txt_) {
		text = std::move(txt_);
		if (text8.GetSharedCount() != 1) text8 = MakeShared<std::string>();
		text8->clear();
		text8->reserve(text.size());
		StringU32ToU8(*text8, text);
		byteOffsets.clear();
		byteOffsets.reserve(text.size() + text.size() / 8 + 32);
		byteOffsets.push_back(0);
		for (auto c : text) byteOffsets.push_back(byteOffsets.back() + TextInputUtf8Length(c));
		caret = selectionAnchor = text.size();
		ApplyText();
	}

	void TextInput::NotifyChanged() {
		// Ordinary notifications share the buffer. A nested edit detaches it.
		auto snapshot = text8;
		onChanged(*snapshot);
	}

	void TextInput::ReplaceText(size_t first_, size_t last_, std::u32string_view inserted_) {
		auto resolvedFont = Font();
		auto hadText = !text.empty();
		auto byteFirst = byteOffsets[first_], byteLast = byteOffsets[last_];
		std::vector<size_t> insertedBytes{ 0 };
		std::vector<double> insertedAdvances{ 0.0 };
		auto s = resolvedFont ? (double)fontSize / resolvedFont->fontSize : 1.0;
		if (hadText && negativeAdvances) {
			for (auto i = first_; i < last_ && negativeAdvances; ++i) {
				if (advances[i + 1] < advances[i]) --negativeAdvances;
			}
		}
		for (auto c : inserted_) {
			insertedBytes.push_back(insertedBytes.back() + TextInputUtf8Length(c));
			auto r = resolvedFont ? resolvedFont->Get(c) : nullptr;
			auto advance = r ? r->xadvance * s : fontSize;
			insertedAdvances.push_back(insertedAdvances.back() + advance);
			if (advance < 0) ++negativeAdvances;
			if (r && r->width && r->height) {
				// Conservative bounds remain safe when an extreme glyph is removed.
				glyphMinX = std::min(glyphMinX, r->xoffset * s);
				glyphMaxX = std::max(glyphMaxX, (r->xoffset + r->width) * s);
			}
		}
		auto encoded = StringU32ToU8(inserted_);
		if (text8.GetSharedCount() != 1) text8 = MakeShared<std::string>(*text8);
		text8->replace(byteFirst, byteLast - byteFirst, encoded);
		TextInputReplaceOffsets(byteOffsets, first_, last_, insertedBytes);
		text.replace(first_, last_ - first_, inserted_);
		caret = std::min(caret, text.size());
		selectionAnchor = std::min(selectionAnchor, text.size());
		if (!hadText || text.empty()) {
			// Switching between text and placeholder changes the whole display.
			ApplyText();
		}
		else {
			TextInputReplaceOffsets(advances, first_, last_, insertedAdvances);
			advancesSorted = negativeAdvances == 0;
			blinkTime = GameBase::instance->time;
			EnsureCaretVisible();
			contentDirty = true;
		}
	}

	void TextInput::ApplyText() {
		metricsDirty = false;
		auto resolvedFont = Font();
		advances.clear();
		auto const& displayed = text.empty() ? placeholder : text;
		advances.reserve(displayed.size() + displayed.size() / 8 + 32);
		advances.push_back(0.0);
		glyphMinX = glyphMaxX = 0;
		advancesSorted = true;
		negativeAdvances = 0;
		auto s = resolvedFont ? (double)fontSize / resolvedFont->fontSize : 1.0;
		for (auto c : displayed) {
			auto r = resolvedFont ? resolvedFont->Get(c) : nullptr;
			auto advance = r ? r->xadvance * s : fontSize;
			advances.push_back(advances.back() + advance);
			if (advance < 0) ++negativeAdvances;
			if (r && r->width && r->height) {
				glyphMinX = std::min(glyphMinX, r->xoffset * s);
				glyphMaxX = std::max(glyphMaxX, (r->xoffset + r->width) * s);
			}
		}
		advancesSorted = negativeAdvances == 0;
		blinkTime = GameBase::instance->time;
		EnsureCaretVisible();
		contentDirty = true;
	}

	void TextInput::RefreshContent() {
		auto resolvedFont = Font();
		auto contentSize = size - paddings.Total();
		contentMin = worldMinXY + paddings.LeftBottom() * worldScale;
		contentMax = contentMin + contentSize * worldScale;
		contentVisible = resolvedFont && contentSize.x > 0 && contentSize.y > 0 && worldScale.x > 0 && worldScale.y > 0;
		glyphs.clear();
		contentDirty = false;
		if (!contentVisible) return;
		auto layoutScale = (double)fontSize / resolvedFont->fontSize;
		auto s = (float)layoutScale;
		auto lineHeight = resolvedFont->lineHeight * s;
		auto origin = contentMin + XY{ 0, (contentSize.y - lineHeight) * 0.5f } * worldScale;
		auto const& displayed = text.empty() ? placeholder : text;
		size_t begin{}, end = displayed.size();
		if (advancesSorted) {
			// Bearings can extend past either side of the pen position.
			auto terminal = advances.end() - 1;
			begin = std::upper_bound(advances.begin(), terminal, scrollX - glyphMaxX) - advances.begin();
			end = std::lower_bound(advances.begin(), terminal, scrollX + contentSize.x - glyphMinX) - advances.begin();
		}
		for (auto i = begin; i < end; ++i) {
			auto r = resolvedFont->Get(displayed[i]);
			if (!r || !r->width || !r->height) continue;
			Shader_QuadData q;
			q.anchor = 0;
			q.texRect = { r->x, r->y, r->width, r->height };
			q.pos = origin + XY{ (float)(advances[i] - scrollX + r->xoffset * layoutScale),
				lineHeight - (r->yoffset + r->height) * s } * worldScale;
			q.scale = worldScale * s;
			if (TextInputClipQuad(q, contentMin, contentMax)) {
				glyphs.push_back({ r->texId, q });
			}
		}
		auto first = std::min(caret, selectionAnchor), last = std::max(caret, selectionAnchor);
		auto clippedX = [&](double x) { return (float)std::clamp(x - scrollX, 0.0, (double)contentSize.x); };
		auto left = clippedX(advances[first]), right = clippedX(advances[last]);
		selectionPos = origin + XY{ left, 0 } * worldScale;
		selectionSize = XY{ std::max(0.f, right - left), lineHeight } * worldScale;
		left = clippedX(advances[caret]);
		right = clippedX(advances[caret] + 2.0);
		caretPos = origin + XY{ left, 0 } * worldScale;
		caretSize = XY{ right - left, lineHeight } * worldScale;
	}

	void TextInput::EnsureCaretVisible() {
		auto oldScrollX = scrollX;
		auto width = (double)std::max(0.f, size.x - paddings.LeftRight());
		auto x = advances[caret];
		scrollX = std::clamp(scrollX, 0.0, std::max(0.0, (text.empty() ? 0.0 : advances.back()) + 2.0 - width));
		if (x < scrollX) scrollX = x;
		else if (x + 2.0 > scrollX + width) scrollX = std::max(0.0, x + 2.0 - width);
		if (scrollX != oldScrollX) contentDirty = true;
	}

	bool TextInput::CanInput() const {
		if (!parent) return false;
		for (auto n = (Node const*)this; n; n = n->parent.TryGetPointer()) {
			if (!n->enabled || !n->IsShown()) return false;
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
		auto changed = std::u32string_view(text).substr(first, last - first) != inserted;
		if (changed) ReplaceText(first, last, inserted);
		SetCaretPosition(first + inserted.size());
		if (changed) NotifyChanged();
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
				auto s = text8->substr(byteOffsets[first], byteOffsets[last] - byteOffsets[first]);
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
		else if ((key_ == GLFW_KEY_ENTER || key_ == GLFW_KEY_KP_ENTER) && action_ == GLFW_PRESS) {
			auto snapshot = text8;
			onSubmit(*snapshot);
		}
		else if (key_ == GLFW_KEY_ESCAPE) LostFocus();
		return 1;
	}

	size_t TextInput::MousePosToCaret() {
		auto x = (double)ToLocalPos(GameBase::instance->mousePos).x - paddings.left + scrollX;
		if (advancesSorted) {
			size_t first{}, last = text.size();
			while (first < last) {
				auto mid = first + (last - first) / 2;
				if (x < (advances[mid] + advances[mid + 1]) * 0.5) last = mid;
				else first = mid + 1;
			}
			return first;
		}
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

	void TextInput::TransUpdate() {
		MouseEventHandlerNode::TransUpdate();
		background.worldMinXY = worldMinXY;
		background.size = size;
		background.worldScale = worldScale;
		background.alpha = alpha;
		background.TransUpdate();
		contentDirty = true;
	}

	void TextInput::Draw() {
		auto& g = *GameBase::instance;
		auto colorplus = background.s9.colorplus;
		background.Draw();
		if (contentDirty) RefreshContent();
		if (!contentVisible) return;
		auto tint = [&](RGBA8 c) {
			c.a = (uint8_t)(c.a * alpha);
			return c;
		};
		auto drawRect = [&](XY pos, XY size, RGBA8 c) {
			auto& frame = g.uiTextInputRect;
			Shader_QuadData q;
			q.Fill(frame, pos, 0, size / frame.Size(), 0, colorplus, c);
			if (TextInputClipQuad(q, contentMin, contentMax)) *g.Quad().Alloc(frame, 1) = q;
		};
		if (focused && caret != selectionAnchor) {
			drawRect(selectionPos, selectionSize, tint(selectionColor));
		}
		auto c = tint(text.empty() ? placeholderColor : color);
		for (auto const& glyph : glyphs) {
			auto out = g.Quad().Alloc(glyph.texture, 1);
			*out = glyph.quad;
			out->color = c;
			out->colorplus = colorplus;
		}
		if (focused && fmodf(g.time - blinkTime, 1.f) < 0.5f) drawRect(caretPos, caretSize, tint(caretColor));
	}
}
