#include "pch.h"
#include "game.h"
#include "scene_spreadsheet.h"
#include "scene_menu.h"

namespace {
	constexpr xx::RGBA8 ink{ 39, 49, 57, 255 }, muted{ 105, 116, 123, 255 };
	constexpr xx::RGBA8 green{ 16, 124, 65, 255 }, paleGreen{ 222, 240, 229, 255 };
	constexpr xx::RGBA8 white{ 255, 255, 255, 255 }, line{ 218, 224, 228, 255 };
	constexpr xx::RGBA8 chrome{ 246, 248, 249, 255 }, selected{ 231, 242, 235, 255 };
	constexpr xx::RGBA8 negative{ 186, 67, 56, 255 };
	bool Shift() { return gg.keyboard[GLFW_KEY_LEFT_SHIFT] || gg.keyboard[GLFW_KEY_RIGHT_SHIFT]; }
}

void SceneSpreadsheet::Init() {
	handledWheel = gg.wheelTimeouts;
	ui.Emplace()->InitRoot(1);
	grid = ui->Make<Grid>();
	grid->scene = this;
	editor = ui->Make<Editor>();
	editor->scene = this;
	auto skin = xx::MakeShared<xx::Skin>(*gg.defaultSkin);
	auto& normal = skin->textInput.normal;
	normal.background.frame = gg.tp_base.ui_dot;
	normal.background.center = { 0, 0, 1, 1 };
	normal.background.textureScale = 1;
	normal.background.color = white;
	normal.paddings = { 6, 8, 6, 8 };
	normal.textColor = ink;
	normal.caretColor = green;
	normal.selectionColor = { 110, 177, 137, 100 };
	skin->textInput.highlight = skin->textInput.dark = normal;
	editor->SetSkin(skin);
	editor->Init(20, {}, gg.a7, { 500, 30 }, 16);
	editor->SetMaxLength(1024);
	editor->onFocus = [this] { editing = true; notice.clear(); };
	editor->onSubmit = [this](std::string const&) {
		FinishEdit(true);
		Select(activeRow + 1, activeColumn);
		FocusGrid();
	};
	OnResize(false);
	Select(activeRow, activeColumn);
	FocusGrid();
}

std::string SceneSpreadsheet::ColumnName(int column) {
	std::string name;
	for (++column; column; column = (column - 1) / 26) name.insert(name.begin(), char('A' + (column - 1) % 26));
	return name;
}

std::string SceneSpreadsheet::Address() const {
	return std::format("{}{}", ColumnName(activeColumn), activeRow + 1);
}

std::string SceneSpreadsheet::Value(int row, int column) const {
	if (auto it = edits.find(row * columns + column); it != edits.end()) return it->second;
	static constexpr std::string_view headings[]{ "Order ID", "Product", "Region", "Owner", "Status", "Units",
		"Price", "Revenue", "Target", "Margin %", "Ship date", "Channel" };
	if (!row) return column < std::size(headings) ? std::string(headings[column]) : std::format("Metric {:02}", column - 11);
	static constexpr std::string_view products[]{ "Keyboard", "Monitor", "USB Hub", "Notebook", "Headset", "Webcam", "Dock", "Mouse" };
	static constexpr std::string_view regions[]{ "East", "West", "North", "South", "Central" };
	static constexpr std::string_view owners[]{ "Alex Chen", "Mia Wang", "Leo Zhang", "Eva Liu", "Sam Wu", "Ivy Lin" };
	static constexpr std::string_view states[]{ "Shipped", "Pending", "Shipped", "Paid", "Shipped", "Review" };
	int units = 12 + (row * 37) % 240;
	int price = 19 + (row * 13) % 180;
	switch (column) {
	case 0: return std::format("SO-{:05}", row);
	case 1: return std::string(products[(row - 1) % std::size(products)]);
	case 2: return std::string(regions[(row - 1) % std::size(regions)]);
	case 3: return std::string(owners[(row - 1) % std::size(owners)]);
	case 4: return std::string(states[(row - 1) % std::size(states)]);
	case 5: return std::to_string(units);
	case 6: return std::format("{}.00", price);
	case 7: return std::format("{}.00", units * price);
	case 8: return std::format("{}.00", (units + 20) * price);
	case 9: return std::format("{}.{}%", 12 + row % 29, row % 10);
	case 10: return std::format("2026-12-{:02}", 1 + (row - 1) % 28);
	case 11: return row % 3 ? "Online" : "Retail";
	default: return std::format("{}.{:02}", (row * 31 + column * 17) % 9000 - 1000, (row + column) % 100);
	}
}

void SceneSpreadsheet::OnResize(bool) {
	width = gg.windowSize.x;
	height = gg.windowSize.y;
	bodyTop = gridTop + columnHeader;
	bodyBottom = std::max(bodyTop + 1, height - 66);
	viewport = { std::max(1.f, width - rowHeader - barSize), bodyBottom - bodyTop };
	ui->Resize(1);
	grid->InitDerived<Grid>(10, { -width / 2, height / 2 }, gg.a7, 1, { width, height });
	editor->position = { -width / 2 + 126, height / 2 - 88 };
	editor->size = { std::max(1.f, width - 138), 30 };
	editor->FillTrans();
	ClampScroll();
	dirty = true;
}

void SceneSpreadsheet::OnFocus(bool focused) {
	if (!focused) { FinishEdit(true); dragMode = 0; grid->SetToUIHandler(false); }
	else FocusGrid();
}

void SceneSpreadsheet::FocusGrid() {
	gg.SetUIKeyboardHandler(xx::WeakFromThis(static_cast<xx::MouseEventHandlerNode*>(grid.pointer)));
}

void SceneSpreadsheet::ClampScroll() {
	scroll.x = std::clamp(scroll.x, 0.f, std::max(0.f, columns * cellWidth - viewport.x));
	scroll.y = std::clamp(scroll.y, 0.f, std::max(0.f, rows * cellHeight - viewport.y));
}

void SceneSpreadsheet::Select(int row, int column, bool extend, bool reveal) {
	FinishEdit(true);
	activeRow = std::clamp(row, 0, rows - 1);
	activeColumn = std::clamp(column, 0, columns - 1);
	if (!extend) { anchorRow = activeRow; anchorColumn = activeColumn; }
	if (reveal) {
		float x = activeColumn * cellWidth, y = activeRow * cellHeight;
		if (x < scroll.x) scroll.x = x;
		else if (x + cellWidth > scroll.x + viewport.x) scroll.x = x + cellWidth - viewport.x;
		if (y < scroll.y) scroll.y = y;
		else if (y + cellHeight > scroll.y + viewport.y) scroll.y = y + cellHeight - viewport.y;
		ClampScroll();
	}
	editor->SetText(Value(activeRow, activeColumn));
	notice.clear();
}

void SceneSpreadsheet::BeginEdit(bool replace) {
	if (editing) return;
	editor->SetText(replace ? "" : Value(activeRow, activeColumn));
	editor->SetFocus();
	editor->SelectAll();
}

void SceneSpreadsheet::FinishEdit(bool commit) {
	if (!editing) return;
	editing = false;
	if (commit) {
		auto value = editor->GetText();
		if (value != Value(activeRow, activeColumn)) {
			edits[activeRow * columns + activeColumn] = std::move(value);
			dirty = true;
		}
	}
	editor->LostFocus();
	editor->SetText(Value(activeRow, activeColumn));
}

bool SceneSpreadsheet::HandleESC() {
	if (!editing) return false;
	FinishEdit(false);
	FocusGrid();
	return true;
}

void SceneSpreadsheet::Copy() {
	FinishEdit(true);
	std::string text;
	for (int r = std::min(anchorRow, activeRow); r <= std::max(anchorRow, activeRow); ++r) {
		if (r != std::min(anchorRow, activeRow)) text += '\n';
		for (int c = std::min(anchorColumn, activeColumn); c <= std::max(anchorColumn, activeColumn); ++c) {
			if (c != std::min(anchorColumn, activeColumn)) text += '\t';
			text += Value(r, c);
		}
	}
	if (gg.wnd && gg.wnd->SetClipboardText(text)) notice = "Selection copied";
}

XY SceneSpreadsheet::Mouse() const { return { gg.mousePos.x + width / 2, height / 2 - gg.mousePos.y }; }

XY SceneSpreadsheet::Thumb(bool vertical) const {
	float track = vertical ? viewport.y : viewport.x;
	float content = vertical ? rows * cellHeight : columns * cellWidth;
	float length = std::min(track, std::max(28.f, track * track / content));
	float offset = (vertical ? scroll.y : scroll.x) / std::max(1.f, content - track) * (track - length);
	return { offset, length };
}

void SceneSpreadsheet::Drag() {
	auto p = Mouse();
	if (dragMode == 2 || dragMode == 3) {
		bool vertical = dragMode == 3;
		auto thumb = Thumb(vertical);
		float track = vertical ? viewport.y : viewport.x;
		float content = vertical ? rows * cellHeight : columns * cellWidth;
		float pos = (vertical ? p.y - bodyTop : p.x - rowHeader) - dragOffset;
		float value = pos / std::max(1.f, track - thumb.y) * std::max(0.f, content - track);
		(vertical ? scroll.y : scroll.x) = value;
		ClampScroll();
	}
	else if (dragMode == 1) {
		// Continue selecting and scroll when the pointer reaches a viewport edge.
		if (p.x < rowHeader) scroll.x -= cellWidth;
		else if (p.x > rowHeader + viewport.x) scroll.x += cellWidth;
		if (p.y < bodyTop) scroll.y -= cellHeight;
		else if (p.y > bodyBottom) scroll.y += cellHeight;
		ClampScroll();
		Select(int((std::clamp(p.y - bodyTop, 0.f, viewport.y - 1) + scroll.y) / cellHeight),
			int((std::clamp(p.x - rowHeader, 0.f, viewport.x - 1) + scroll.x) / cellWidth), true, false);
	}
}

int32_t SceneSpreadsheet::Grid::OnMouseDown(int32_t button) {
	if (button != GLFW_MOUSE_BUTTON_LEFT) return 0;
	auto& s = *scene;
	auto p = s.Mouse();
	s.FinishEdit(true);
	s.FocusGrid();
	if (p.y < 34 && p.x > s.width - 156) { gg.SwitchScene<SceneMenu>(); return 1; }
	if (p.y >= 42 && p.y < 76) {
		if (p.x < 140) s.BeginEdit();
		else if (p.x < 244) s.Copy();
		else if (p.x < 398) {
			s.edits.clear(); s.dirty = true;
			s.scroll = {}; s.Select(1, 1); s.notice = "Demo reset";
		}
		return 1;
	}
	if (p.y >= s.bodyTop && p.y < s.bodyBottom && p.x >= s.rowHeader + s.viewport.x) {
		auto thumb = s.Thumb(true);
		s.dragMode = 3;
		s.dragOffset = p.y - s.bodyTop - thumb.x;
		if (s.dragOffset < 0 || s.dragOffset > thumb.y) s.dragOffset = thumb.y / 2;
	}
	else if (p.y >= s.bodyBottom && p.y < s.bodyBottom + s.barSize && p.x >= s.rowHeader && p.x < s.rowHeader + s.viewport.x) {
		auto thumb = s.Thumb(false);
		s.dragMode = 2;
		s.dragOffset = p.x - s.rowHeader - thumb.x;
		if (s.dragOffset < 0 || s.dragOffset > thumb.y) s.dragOffset = thumb.y / 2;
	}
	else if (p.y >= s.gridTop && p.y < s.bodyBottom && p.x < s.rowHeader + s.viewport.x) {
		int r = int((p.y - s.bodyTop + s.scroll.y) / s.cellHeight);
		int c = int((p.x - s.rowHeader + s.scroll.x) / s.cellWidth);
		if (p.x < s.rowHeader && p.y < s.bodyTop) {
			s.Select(0, 0); s.Select(s.rows - 1, s.columns - 1, true, false);
		}
		else if (p.y < s.bodyTop) {
			s.Select(0, c, false, false); s.Select(s.rows - 1, c, true, false);
		}
		else if (p.x < s.rowHeader) {
			s.Select(r, 0, false, false); s.Select(r, s.columns - 1, true, false);
		}
		else {
			bool doubleClick = r == s.lastClickRow && c == s.lastClickColumn && gg.time - s.lastClickTime < 0.35f;
			s.Select(r, c, Shift(), false);
			s.lastClickRow = r; s.lastClickColumn = c; s.lastClickTime = gg.time;
			if (doubleClick) { s.BeginEdit(); return 1; }
			s.dragMode = 1;
		}
	}
	if (s.dragMode) { SetToUIHandler(true); if (s.dragMode != 1) s.Drag(); }
	return 1;
}

int32_t SceneSpreadsheet::Grid::OnMouseMove() {
	if (scene->dragMode) { scene->Drag(); return 1; }
	return 0;
}

int32_t SceneSpreadsheet::Grid::OnMouseUp(int32_t button) {
	if (button != GLFW_MOUSE_BUTTON_LEFT) return 0;
	scene->dragMode = 0;
	SetToUIHandler(false);
	return 1;
}

int32_t SceneSpreadsheet::Grid::OnKey(int32_t key, int32_t action, int32_t mods) {
	if (key == GLFW_KEY_ESCAPE) return 0;
	if (action == GLFW_RELEASE) return 1;
	auto& s = *scene;
	bool extend = (mods & GLFW_MOD_SHIFT) != 0, control = (mods & GLFW_MOD_CONTROL) != 0;
	int r = s.activeRow, c = s.activeColumn;
	if (control && key == GLFW_KEY_C) { s.Copy(); return 1; }
	if (control && key == GLFW_KEY_A) { s.Select(0, 0, false, false); s.Select(s.rows - 1, s.columns - 1, true, false); return 1; }
	if (control && key == GLFW_KEY_V) {
		s.BeginEdit(true);
		s.editor->OnKey(key, action, mods);
		return 1;
	}
	switch (key) {
	case GLFW_KEY_LEFT: c = control ? 0 : c - 1; break;
	case GLFW_KEY_RIGHT: c = control ? s.columns - 1 : c + 1; break;
	case GLFW_KEY_UP: r = control ? 0 : r - 1; break;
	case GLFW_KEY_DOWN: r = control ? s.rows - 1 : r + 1; break;
	case GLFW_KEY_TAB: c += extend ? -1 : 1; extend = false; break;
	case GLFW_KEY_PAGE_UP: r -= std::max(1, int(s.viewport.y / s.cellHeight)); break;
	case GLFW_KEY_PAGE_DOWN: r += std::max(1, int(s.viewport.y / s.cellHeight)); break;
	case GLFW_KEY_HOME: c = 0; if (control) r = 0; break;
	case GLFW_KEY_END: c = s.columns - 1; if (control) r = s.rows - 1; break;
	case GLFW_KEY_F2:
	case GLFW_KEY_ENTER:
	case GLFW_KEY_KP_ENTER: s.BeginEdit(); return 1;
	case GLFW_KEY_DELETE:
	case GLFW_KEY_BACKSPACE:
		for (int row = std::min(s.anchorRow, r); row <= std::max(s.anchorRow, r); ++row)
			for (int col = std::min(s.anchorColumn, c); col <= std::max(s.anchorColumn, c); ++col)
				s.edits[row * s.columns + col] = "";
		s.dirty = true; s.editor->SetText(""); return 1;
	default: return control ? 1 : 0;
	}
	s.Select(r, c, extend);
	return 1;
}

void SceneSpreadsheet::Grid::OnChar(char32_t c) {
	if (c < U' ' || c == 127) return;
	scene->BeginEdit(true);
	scene->editor->OnChar(c);
}

int32_t SceneSpreadsheet::Editor::OnKey(int32_t key, int32_t action, int32_t mods) {
	if (key == GLFW_KEY_ESCAPE) { if (action == GLFW_PRESS) scene->HandleESC(); return 1; }
	if (key == GLFW_KEY_TAB) {
		if (action == GLFW_PRESS) {
			scene->FinishEdit(true);
			scene->Select(scene->activeRow, scene->activeColumn + ((mods & GLFW_MOD_SHIFT) ? -1 : 1));
			scene->FocusGrid();
		}
		return 1;
	}
	return TextInput::OnKey(key, action, mods);
}

void SceneSpreadsheet::Editor::OnKeyboardFocusLost() {
	TextInput::OnKeyboardFocusLost();
	scene->FinishEdit(true);
}

void SceneSpreadsheet::Update() {
	if (!gg.focused) return;
	auto p = Mouse();
	if (dragMode == 1 && gg.time >= nextAutoScroll
		&& (p.x < rowHeader || p.x > rowHeader + viewport.x || p.y < bodyTop || p.y > bodyBottom)) {
		nextAutoScroll = gg.time + 0.05f;
		Drag();
	}
	// The engine re-presses wheel buttons for 50ms; a timeout identifies one wheel event.
	auto wheel = [this](int axis) {
		auto timeout = gg.wheelTimeouts[axis];
		bool changed = timeout > handledWheel[axis];
		handledWheel[axis] = timeout;
		return changed;
	};
	std::array<bool, 4> ticks{ wheel(0), wheel(1), wheel(2), wheel(3) };
	if (p.y >= gridTop && p.y <= bodyBottom + barSize) {
		float dy{}, dx{};
		if (ticks[0]) dy -= cellHeight * 3;
		if (ticks[1]) dy += cellHeight * 3;
		if (ticks[2]) dx -= cellWidth;
		if (ticks[3]) dx += cellWidth;
		if (Shift()) { dx += dy / cellHeight * cellWidth; dy = 0; }
		scroll += XY{ dx, dy };
		ClampScroll();
	}
}

void SceneSpreadsheet::RefreshCells() {
	int firstRow = int(scroll.y / cellHeight), firstColumn = int(scroll.x / cellWidth);
	int countRows = int(std::ceil(viewport.y / cellHeight)) + 1;
	int countColumns = int(std::ceil(viewport.x / cellWidth)) + 1;
	if (!dirty && firstRow == cachedRow && firstColumn == cachedColumn && countRows == cachedRows && countColumns == cachedColumns) return;
	cachedRow = firstRow; cachedColumn = firstColumn; cachedRows = countRows; cachedColumns = countColumns;
	dirty = false;
	visibleCells.clear();
	for (int r = firstRow; r < std::min(rows, firstRow + countRows); ++r)
		for (int c = firstColumn; c < std::min(columns, firstColumn + countColumns); ++c) {
			auto value = Value(r, c);
			bool numeric = !value.empty() && (std::isdigit(static_cast<unsigned char>(value.front())) || value.front() == '-');
			visibleCells.push_back({ r, c, xx::StringU8ToU32(value), numeric });
		}
}

void SceneSpreadsheet::Rect(float x, float y, float w, float h, xx::RGBA8 color) {
	if (w <= 0 || h <= 0) return;
	auto& dot = gg.tp_base.ui_dot;
	gg.Quad().Draw(dot.tex, dot.uvRect, { x - width / 2, height / 2 - y }, gg.a7,
		{ w / dot.uvRect.w, h / dot.uvRect.h }, 0, 1, color);
}

void SceneSpreadsheet::Text(std::string_view text, float x, float y, xx::RGBA8 color, float size, float maxWidth, int align) {
	Text(xx::StringU8ToU32(text), x, y, color, size, maxWidth, align);
}

void SceneSpreadsheet::Text(std::u32string_view text, float x, float y, xx::RGBA8 color, float size, float maxWidth, int align) {
	float scale = size / gg.font0->fontSize, length{};
	for (auto c : text) if (auto g = gg.font0->Get(c)) length += g->xadvance * scale;
	float offset = align == 1 ? std::max(0.f, (maxWidth - length) / 2) : align == 2 ? std::max(0.f, maxWidth - length) : 0;
	float end = x + maxWidth;
	x += offset;
	auto& q = gg.Quad();
	for (auto c : text) {
		auto g = gg.font0->Get(c);
		if (!g) { x += size; continue; }
		float gx = x + g->xoffset * scale;
		if (gx >= end) break;
		xx::UVRect uv{ g->x, g->y, g->width, g->height };
		uv.w = uint16_t(std::min(float(uv.w), std::max(0.f, (end - gx) / scale)));
		if (uv.w) q.Draw(g->texId, uv, { gx - width / 2, height / 2 - y - g->yoffset * scale - g->height * scale },
			0, scale, 0, 1, color);
		x += g->xadvance * scale;
	}
}

void SceneSpreadsheet::Draw() {
	RefreshCells();
	Rect(0, 0, width, height, white);
	Rect(0, 0, width, 34, green);
	Text("XX SHEETS", 18, 9, white);
	if (width > 720) Text("Operations / Sales ledger", 154, 9, white);
	Text("Back to menu", width - 140, 9, white);
	Rect(0, 34, width, 46, chrome);
	Rect(16, 44, 116, 30, paleGreen);
	Text("Edit cell", 34, 51, green);
	Text("Copy", 162, 51, ink);
	Text("Reset demo", 262, 51, ink);
	if (width > 950) Text("10,000 rows  x  52 columns", width - 294, 51, muted);
	Rect(0, 80, width, 48, chrome);
	Rect(12, 88, 78, 30, white);
	Text(Address(), 18, 95, green, 16, 66, 1);
	Text("fx", 100, 95, muted);
	Rect(124, 86, width - 134, 34, editing ? green : line);
	gg.DrawNode(ui);

	Rect(0, gridTop, width, columnHeader, chrome);
	Rect(0, bodyTop, rowHeader, viewport.y, chrome);
	int r0 = std::min(activeRow, anchorRow), r1 = std::max(activeRow, anchorRow);
	int c0 = std::min(activeColumn, anchorColumn), c1 = std::max(activeColumn, anchorColumn);
	float selectionX = rowHeader + c0 * cellWidth - scroll.x;
	float selectionY = bodyTop + r0 * cellHeight - scroll.y;

	// Three clips keep data and each frozen header independent while scrolling.
	scissor.DirectDrawTo({ rowHeader - width / 2, height / 2 - bodyBottom }, viewport, [&] {
		for (int r = cachedRow; r < std::min(rows, cachedRow + cachedRows); ++r) {
			float y = bodyTop + r * cellHeight - scroll.y;
			if (!r) Rect(rowHeader, y, viewport.x, cellHeight, paleGreen);
			else if (!(r % 2)) Rect(rowHeader, y, viewport.x, cellHeight, { 250, 252, 251, 255 });
		}
		Rect(selectionX, selectionY, (c1 - c0 + 1) * cellWidth, (r1 - r0 + 1) * cellHeight, selected);
		Rect(rowHeader + activeColumn * cellWidth - scroll.x, bodyTop + activeRow * cellHeight - scroll.y, cellWidth, cellHeight, white);
		for (int r = cachedRow; r <= std::min(rows, cachedRow + cachedRows); ++r)
			Rect(rowHeader, bodyTop + r * cellHeight - scroll.y, viewport.x, 1, line);
		for (int c = cachedColumn; c <= std::min(columns, cachedColumn + cachedColumns); ++c)
			Rect(rowHeader + c * cellWidth - scroll.x, bodyTop, 1, viewport.y, line);
		for (auto const& cell : visibleCells) {
			auto color = !cell.row ? green : cell.column == 4 ? green : !cell.text.empty() && cell.text.front() == '-' ? negative : ink;
			Text(cell.text, rowHeader + cell.column * cellWidth - scroll.x + 6,
				bodyTop + cell.row * cellHeight - scroll.y + 3, color, 16, cellWidth - 12, cell.numeric && cell.row ? 2 : 0);
		}
		float sw = (c1 - c0 + 1) * cellWidth, sh = (r1 - r0 + 1) * cellHeight;
		Rect(selectionX, selectionY, sw, 2, green);
		Rect(selectionX, selectionY + sh - 2, sw, 2, green);
		Rect(selectionX, selectionY, 2, sh, green);
		Rect(selectionX + sw - 2, selectionY, 2, sh, green);
	});
	scissor.DirectDrawTo({ rowHeader - width / 2, height / 2 - bodyTop }, { viewport.x, columnHeader }, [&] {
		for (int c = cachedColumn; c < std::min(columns, cachedColumn + cachedColumns); ++c) {
			float x = rowHeader + c * cellWidth - scroll.x;
			if (c >= c0 && c <= c1) Rect(x, gridTop, cellWidth, columnHeader, paleGreen);
			Text(ColumnName(c), x, gridTop + 5, c >= c0 && c <= c1 ? green : muted, 16, cellWidth, 1);
			Rect(x, gridTop, 1, columnHeader, line);
		}
	});
	scissor.DirectDrawTo({ -width / 2, height / 2 - bodyBottom }, { rowHeader, viewport.y }, [&] {
		for (int r = cachedRow; r < std::min(rows, cachedRow + cachedRows); ++r) {
			float y = bodyTop + r * cellHeight - scroll.y;
			if (r >= r0 && r <= r1) Rect(0, y, rowHeader, cellHeight, paleGreen);
			Text(std::to_string(r + 1), 4, y + 3, r >= r0 && r <= r1 ? green : muted, 16, rowHeader - 12, 2);
			Rect(0, y, rowHeader, 1, line);
		}
	});
	Rect(0, gridTop, rowHeader, columnHeader, chrome);
	Text("+", 20, gridTop + 5, muted);
	Rect(rowHeader - 1, gridTop, 1, bodyBottom - gridTop, line);
	Rect(0, bodyTop - 1, width, 1, line);
	Rect(rowHeader, bodyBottom, viewport.x, barSize, chrome);
	Rect(rowHeader + viewport.x, bodyTop, barSize, viewport.y + barSize, chrome);
	auto horizontal = Thumb(false), vertical = Thumb(true);
	Rect(rowHeader + horizontal.x + 2, bodyBottom + 3, std::max(1.f, horizontal.y - 4), 8, { 174, 186, 180, 255 });
	Rect(rowHeader + viewport.x + 3, bodyTop + vertical.x + 2, 8, std::max(1.f, vertical.y - 4), { 174, 186, 180, 255 });
	Rect(0, bodyBottom + barSize, width, 30, chrome);
	Rect(42, bodyBottom + barSize, 106, 28, white);
	Rect(42, bodyBottom + barSize + 27, 106, 3, green);
	Text("Sales", 74, bodyBottom + barSize + 7, green);
	if (width > 900) Text("Wheel: scroll   Shift+wheel: sideways   F2 / double-click: edit", 180, bodyBottom + barSize + 7, muted);
	float statusY = height - 22;
	Rect(0, statusY - 1, width, 1, line);
	Text(editing ? "Editing  |  Enter: save   Esc: cancel" : notice.empty() ? "Ready" : notice, 14, statusY + 3, muted);
	if (width > 740) Text(std::format("{}:{}   |   {} cells   |   {} edits", ColumnName(c0) + std::to_string(r0 + 1),
		ColumnName(c1) + std::to_string(r1 + 1), (r1 - r0 + 1) * (c1 - c0 + 1), edits.size()), width - 510, statusY + 3, muted);
	Text("100%", width - 54, statusY + 3, muted);
}
