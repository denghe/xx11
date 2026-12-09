#pragma once
#include "pch.h"

struct SceneChat : xx::SceneBase {
	xx::Shared<xx::Node> ui;
	xx::Shared<xx::LogView> messages;
	xx::Shared<xx::TextInput> input;

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	void Send();
	void Append(std::string_view author, std::u32string_view text);
};
