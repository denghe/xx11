#pragma once
#include "pch.h"

struct SceneUI : xx::SceneBase {
	static constexpr int32_t pageCount = 17;
	struct NodeState {
		xx::Weak<xx::Node> node;
		bool visible{}, enabled{};
	};
	xx::Shared<xx::Node> ui;
	std::array<xx::Shared<xx::Node>, pageCount> pages;
	std::array<xx::Weak<xx::LabelButton>, pageCount> tabs;
	std::array<std::vector<NodeState>, pageCount> pageStates;
	std::vector<NodeState> modalStates;
	xx::Weak<xx::Label> status, pageTitle, pageDescription, pageNumber;
	xx::Weak<xx::Node> modal;
	xx::Weak<xx::Image> modalShade;
	int32_t activePage{ -1 }, clicks{};

	void Init();
	void Draw() override;
	void OnResize(bool modeChanged_) override;
	bool HandleESC();
	void InitButton(xx::Node& page);
	void InitLabelButton(xx::Node& page);
	void InitLink(xx::Node& page);
	void InitButtonWithIcon(xx::Node& page);
	void InitLabelButtonWithIcon(xx::Node& page);
	void InitCheckBox(xx::Node& page);
	void InitDropDownList(xx::Node& page);
	void InitDropDownList2(xx::Node& page);
	void InitSlider(xx::Node& page);
	void InitTextInput(xx::Node& page);
	void InitLabel(xx::Node& page);
	void InitImage(xx::Node& page);
	void InitScale9(xx::Node& page);
	void InitScrollView(xx::Node& page);
	void InitLogView(xx::Node& page);
	void InitLayouter(xx::Node& page);
	void InitBackground(xx::Node& page);
	void SetPage(int32_t index);
	void SetStatus(std::string_view text);
	void OpenModal(bool dismissOutside = true, bool dim = true);
	void CloseModal();
};
