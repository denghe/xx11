#include "xx_ui_scale9.h"
#include "xx_gamebase.h"

namespace xx {

	Scale9& Scale9::Init(int32_t z_, XY position_, XY anchor_, XY size_
		, Shared<Scale9Config> cfg_) {
		assert(typeId == cTypeId);
		if (cfg_) {
			return Init(z_, position_, anchor_, size_, *cfg_);
		} else {
			return Init(z_, position_, anchor_, size_, GameBase::instance->defaultSkin->cfg_s9_panel_bg);
		}
	}

	Scale9& Scale9::Init(int32_t z_, XY position_, XY anchor_, XY size_
		, Scale9Config const& cfg_) {
		assert(typeId == cTypeId);
		cfg = cfg_;
		Node::InitDerived<Scale9>(z_, position_, anchor_, 1, size_);
		return *this;
	}

	Scale9& Scale9::SetConfig(Shared<Scale9Config> cfg_) {
		if (cfg_) {
			return SetConfig(*cfg_);
		} else {
			return SetConfig(GameBase::instance->defaultSkin->cfg_s9_panel_bg);
		}
	}

	Scale9& Scale9::SetConfig(Scale9Config const& cfg_) {
		cfg = cfg_;
		UpdateS9();
		return *this;
	}

	void Scale9::UpdateS9() {
		s9.frame.tex = cfg.frame.tex;
		s9.frame.uvRect = cfg.frame.uvRect;
		s9.center = {
			XY{ cfg.center.x, cfg.center.y },
			XY{ cfg.center.x + cfg.center.w, cfg.center.y + cfg.center.h }
		};
		s9.pos = worldMinXY;
		s9.size = worldSize;
		s9.anchor = 0.f;
		s9.texScale = cfg.textureScale * worldScale;
		s9.color = { cfg.color.r, cfg.color.g, cfg.color.b, (uint8_t)(cfg.color.a * alpha) };
		s9.colorplus = enabled ? 1.f : 0.5f;
		s9.Update();
	}

	void Scale9::TransUpdate() {
		UpdateS9();
	}

	void Scale9::Draw() {
		s9.Draw();
	}

}
