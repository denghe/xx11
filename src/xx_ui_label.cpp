#include "xx_ui_label.h"

namespace xx {

	Label& Label::Init(int64_t z_, XY position_, XY anchor_, float fontSize_, RGBA8 color_, float colorplus_, Shared<BMFont> bmf_) {
		assert(typeId == cTypeId);
		if (bmf_) txt.bmf = std::move(bmf_);
		else if (!txt.bmf) txt.bmf = GameBase::instance->uiDefaults.font;
		assert(txt.bmf);
		z = z_;
		position = position_;
		anchor = anchor_;
		txt.color = color_;
		txt.colorplus = colorplus_;
		txt.fontSize = fontSize_;
		Refresh();
		return *this;
	}

	Label& Label::SetFont(Shared<BMFont> bmf_) {
		assert(bmf_);
		txt.bmf = std::move(bmf_);
		Refresh();
		return *this;
	}

	Label& Label::SetFontSize(float fontSize_) {
		assert(fontSize_ > 0);
		txt.fontSize = fontSize_;
		Refresh();
		return *this;
	}

	void Label::Clear() {
		txt.text.clear();
		Refresh();
	}

	Label& Label::SetText(void const* txt_, size_t len_, size_t charLen_) {
		txt.AssignText(txt_, len_, charLen_);
		Refresh();
		return *this;
	}

	void Label::Refresh() {
		RebuildGlyphs();
		FillTrans();
	}

	void Label::RebuildGlyphs() {
		txt.Update();
		size = txt.size;
	}

	void Label::TransUpdate() {
		txt.pos = worldMinXY;
		txt.scale = worldScale;
		txt.anchor = 0.f;
	}

	void Label::Draw() {
		txt.Draw(alpha);
	}

}
