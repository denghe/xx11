#pragma once
#include "pch.h"

struct SceneUI : xx::SceneBase {
	xx::Shared<xx::Node> ui;
	std::array<xx::Shared<xx::Node>, 3> pages;
	std::array<xx::Weak<xx::LabelButton>, 3> tabs;
	xx::Weak<xx::Label> status, dynamicLabel;
	xx::Weak<xx::Button> sampleButton;
	xx::Weak<xx::LabelButton> enabledButton;
	xx::Weak<xx::DropDownList> dropdown;
	xx::Weak<xx::Slider> liveSlider, commitSlider;
	xx::Weak<xx::Scale9> scale9Sample;
	xx::Weak<xx::ScrollView> scroll;
	xx::Weak<xx::Node> modal;
	xx::Weak<xx::Image> modalShade;
	int32_t activePage{}, clicks{}, textStep{}, configIndex{}, scrollItemCount{ 12 };

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	bool HandleESC();
	void InitControls(xx::Node& page);
	void InitImages(xx::Node& page);
	void InitLayout(xx::Node& page);
	void SetPage(int32_t index);
	void SetStatus(std::string_view text);
	void FillScroll();
	void OpenModal();
	void CloseModal();
};
