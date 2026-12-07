#pragma once
#include "pch.h"

struct SceneSpreadsheet : xx::SceneBase {
	static constexpr int rows = 10000, columns = 52;
	static constexpr float cellWidth = 96, cellHeight = 22;
	static constexpr float rowHeader = 52, gridTop = 128, columnHeader = 26, barSize = 14;

	struct Grid : xx::MouseEventHandlerNode {
		SceneSpreadsheet* scene{};
		int32_t OnMouseDown(int32_t button) override;
		int32_t OnMouseUp(int32_t button) override;
		int32_t OnMouseMove() override;
		int32_t OnKey(int32_t key, int32_t action, int32_t mods) override;
		void OnChar(char32_t c) override;
	};
	struct Editor : xx::TextInput {
		SceneSpreadsheet* scene{};
		int32_t OnKey(int32_t key, int32_t action, int32_t mods) override;
		void OnKeyboardFocusLost() override;
	};
	struct Cell {
		int row, column;
		std::u32string text;
		bool numeric;
	};

	xx::Shared<xx::Node> ui;
	xx::Shared<Grid> grid;
	xx::Shared<Editor> editor;
	xx::Scissor scissor;
	std::unordered_map<int, std::string> edits;
	std::vector<Cell> visibleCells;
	XY viewport{}, scroll{};
	float width{}, height{}, bodyTop{}, bodyBottom{};
	int activeRow{ 1 }, activeColumn{ 1 }, anchorRow{ 1 }, anchorColumn{ 1 };
	int cachedRow{ -1 }, cachedColumn{ -1 }, cachedRows{}, cachedColumns{};
	int dragMode{}; // 1: selection, 2: horizontal thumb, 3: vertical thumb
	float dragOffset{}, lastClickTime{ -1 };
	float nextAutoScroll{};
	int lastClickRow{ -1 }, lastClickColumn{ -1 };
	bool editing{}, dirty{ true };
	std::string notice;

	void Init();
	void Update() override;
	void Draw() override;
	void OnResize(bool modeChanged) override;
	void OnFocus(bool focused) override;
	void OnMouseWheel(double xoffset, double yoffset) override;
	bool HandleESC();

	static std::string ColumnName(int column);
	std::string Address() const;
	std::string Value(int row, int column) const;
	void Select(int row, int column, bool extend = false, bool reveal = true);
	void BeginEdit(bool replace = false);
	void FinishEdit(bool commit);
	void FocusGrid();
	void Copy();
	void ClampScroll();
	void RefreshCells();
	XY Mouse() const;
	XY Thumb(bool vertical) const;
	void Drag();
	void Rect(float x, float y, float w, float h, xx::RGBA8 color);
	void Text(std::u32string_view text, float x, float y, xx::RGBA8 color,
		float size = 16, float maxWidth = 10000, int align = 0);
	void Text(std::string_view text, float x, float y, xx::RGBA8 color,
		float size = 16, float maxWidth = 10000, int align = 0);
};
