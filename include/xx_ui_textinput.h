#pragma once
#include "xx_ui_button.h"
#include "xx_bmfont.h"
#include "xx_ui_scale9.h"
#include "xx_shader_quad.h"

namespace xx {

	// Single-line editor. Positions and maxLength count Unicode code points.
	// The platform supplies committed characters; leave IME enabled for this control.
	struct TextInput : InteractionNode {
		static constexpr uint32_t cTypeId{ 0x00003111 };

		bool readOnly{};
		Paddings paddings{};
		RGBA8 color{ RGBA8_White }, placeholderColor{ 160, 160, 160, 255 };
		RGBA8 caretColor{ RGBA8_White }, selectionColor{ 45, 100, 180, 180 };
		void (*onStateChanged)(TextInput&, UIState){};
		// Receives a cached UTF-8 snapshot, stable even during reentrant edits.
		std::function<void(std::string const&)> onChanged = [](std::string const&) {};
		std::function<void(std::string const&)> onSubmit = [](std::string const&) {};
		std::function<void()> onFocus = [] {};

		TextInput& Init(int64_t z_, XY position_, XY anchor_, XY size_, float fontSize_ = 32,
			TextInputDefaults const& defaults_ = GameBase::instance->uiDefaults.textInput);
		TextInput& BeginInit(int64_t z_, XY position_, XY anchor_, XY size_, float fontSize_ = 32);
		TextInput& SetDefaults(TextInputDefaults const& cfg);
		TextInput& Commit();
		TextInput& SetColorplus(float v);
		Scale9& RefBackground() { return background; }

		// SetText is silent; SetTextEx calls onChanged only when the value changes.
		TextInput& SetText(std::string_view txt_);
		TextInput& SetText(std::u32string_view txt_);
		TextInput& SetTextEx(std::string_view txt_);
		TextInput& SetTextEx(std::u32string_view txt_);
		TextInput& SetPlaceholder(std::string_view txt_);
		TextInput& SetPlaceholder(std::u32string_view txt_);
		std::string GetText() const;
		std::u32string const& GetText32() const;
		// An empty font restores the font copied by SetDefaults.
		TextInput& SetFont(Shared<BMFont> bmf_);
		TextInput& SetFontSize(float fontSize_);
		TextInput& SetMaxLength(size_t maxLength_); // 0: unlimited; truncation is silent
		size_t GetMaxLength() const;
		TextInput& SetCaretPosition(size_t position_, bool selecting_ = false);
		size_t GetCaretPosition() const;
		TextInput& SetSelection(size_t anchor_, size_t caret_);
		TextInput& SelectAll();

		void SetFocus() override;
		void LostFocus() override;
		void OnKeyboardFocusLost() override;
		int32_t OnKey(int32_t key_, int32_t action_, int32_t mods_) override;
		void OnChar(char32_t c_) override;
		int32_t OnMouseDown(int32_t btnId_) override;
		int32_t OnMouseUp(int32_t btnId_) override;
		int32_t OnMouseMove() override;
		int32_t Update() override;
		void ApplyLayout() override;
		void TransUpdate() override;
		void Draw() override;

	private:
		std::u32string text, placeholder;
		// Byte boundaries let edits replace only the changed UTF-8 fragment.
		// Share only while notifying, and copy on a reentrant edit.
		Shared<std::string> text8{ MakeShared<std::string>() };
		std::vector<size_t> byteOffsets{ 0 };
		Shared<BMFont> bmf, defaultFont;
		BMFont const* Font() const { return bmf ? bmf.pointer : defaultFont.pointer; }
		float fontSize{ 32 }, blinkTime{};
		double scrollX{};
		size_t maxLength{}, caret{}, selectionAnchor{};
		bool dragging{};
		int32_t modifiers{};
		// Prefix positions for the displayed text (including the placeholder).
		// Subtract scrollX before converting to float, even for very long text.
		std::vector<double> advances{ 0.0 };
		double glyphMinX{}, glyphMaxX{};
		bool advancesSorted{ true };
		size_t negativeAdvances{};
		// Draw inline so the background stays behind this control's custom content.
		Scale9 background;
		// Content is clipped on the CPU; any parent scissor stays active.
		// Cache only glyphs that intersect the content rectangle.
		struct Glyph {
			TextureHandle texture{};
			Shader_QuadData quad;
		};
		std::vector<Glyph> glyphs;
		XY contentMin{}, contentMax{};
		XY selectionPos{}, selectionSize{}, caretPos{}, caretSize{};
		// Coalesce layout, scroll and transform changes until Draw.
		bool contentDirty{ true }, contentVisible{}, metricsDirty{};

		bool CanInput() const;
		void AssignText(std::u32string txt_);
		void ReplaceText(size_t first_, size_t last_, std::u32string_view inserted_);
		void NotifyChanged();
		void ApplyText();
		void RefreshContent();
		void EnsureCaretVisible();
		size_t MousePosToCaret();
		void ReplaceSelection(std::u32string_view txt_);
	};
}
