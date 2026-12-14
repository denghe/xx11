#include "pch.h"
#include "scene_ui.h"
#include "scene_ui_helpers.h"

void SceneUI::InitLogView(xx::Node& page) {
	using namespace scene_ui;
	auto streamCard = Card(page, 0, "Append / clear / browse", "Hover for PgUp/PgDn, Home/End; wheel, drag, or bar.");
	auto mixedCard = Card(page, 1, "Mixed content / Layouter", "Each entry can contain text, images and controls.");
	auto capacityCard = Card(page, 2, "100,000 entries / FIFO", "Colored rows with different heights; oldest expires.");
	auto historyCard = Card(page, 3, "History / follow the end", "Scroll up, then append: history keeps its position.");
	auto makeView = [&](xx::Node& card, float height) {
		auto view = card.Make<xx::LogView>();
		view->Init(30, { 20, -84 }, gg.a7, 1, { 420, height });
		view->SetFont(gg.font0);
		return view;
	};
	auto stream = makeView(*streamCard, 84);
	auto mixed = makeView(*mixedCard, 130);
	auto capacity = makeView(*capacityCard, 84);
	auto history = makeView(*historyCard, 84);
	auto addLines = [](xx::LogView& view, int32_t count, int32_t& sequence) {
		for (int32_t i = 0; i < count; ++i) {
			view.Text(std::format("Entry {:06}: appended to the log", ++sequence), 16, 24);
		}
		view.Refresh();
	};
	int32_t initialSequence{};
	addLines(*stream, 12, initialSequence);
	initialSequence = 0;
	addLines(*history, 20, initialSequence);
	auto sw = xx::WeakFromThis(stream.pointer);
	Action(*streamCard, { 20, -178 }, "Add", [this, sw, addLines, sequence = 12]() mutable {
		addLines(*sw, 10, sequence);
		SetStatus(std::format("LogView: {} retained entries.", sw->GetLogCount()));
	});
	Action(*streamCard, { 116, -178 }, "Clear", [this, sw] {
		sw->ClearLogs();
		SetStatus("LogView: cleared the queue and visible content.");
	});
	Action(*streamCard, { 226, -178 }, "Top", [sw] { sw->ScrollToTop(); });
	Action(*streamCard, { 320, -178 }, "End", [sw] { sw->ScrollToEnd(); });

	for (int32_t i = 0; i < 6; ++i) {
		mixed->Append([&, i](xx::Layouter& layout) {
			layout.DefaultLineHeight(38).Image(gg.tp_base.ui_heart, { 24, 24 })
				.Text(std::format("  Mixed entry {}  ", i + 1), 16);
			auto button = layout.target->Make<xx::LabelButton>();
			button->Init(31, 0, gg.a7, 16, {}, Compact(gg.uiDefaults.labelButton)).SetTextFTR("Action").onClicked = [this, i] {
				SetStatus(std::format("LogView: inline action in entry {}.", i + 1));
			};
			layout.Append(*button);
			layout.EndLine().Text("Wrapped text and an inline button share one queued entry.", 16, 24).LineSpace(8);
		});
	}
	mixed->Refresh();

	auto cw = xx::WeakFromThis(capacity.pointer);
	auto addStripes = [](xx::LogView& view, int32_t count, int32_t& sequence) {
		for (int32_t i = 0; i < count; ++i, ++sequence) {
			auto row = xx::MakeShared<xx::Image>();
			row->typeId = xx::Image::cTypeId;
			auto height = 8.f + float(sequence % 3) * 4.f;
			row->Init(31, 0, gg.a7, gg.tp_base.ui_dot,
				{ 220.f + float(sequence % 19) * 8.f, height }, false,
				xx::ImageRadians::Zero, colors[sequence % colors.size()]);
			view.Append(std::move(row), height + 4.f);
		}
		view.Refresh();
	};
	int32_t stripeSequence{};
	addStripes(*capacity, 24, stripeSequence);
	Action(*capacityCard, { 20, -178 }, "Fill 100k", [this, cw, addStripes] {
		cw->ClearLogs();
		int32_t sequence{};
		addStripes(*cw, xx::LogView::cDefaultMaxLogs, sequence);
		SetStatus(std::format("LogView: {} queued rows; {} attached near the viewport.",
			cw->GetLogCount(), cw->RefContent().children.len));
	});
	Action(*capacityCard, { 188, -178 }, "+10", [this, cw, addStripes, sequence = 24]() mutable {
		addStripes(*cw, 10, sequence);
		SetStatus(std::format("LogView: {} retained rows; limit {}.", cw->GetLogCount(), cw->GetMaxLogs()));
	});
	Action(*capacityCard, { 292, -178 }, "Report", [this, cw] {
		SetStatus(std::format("LogView: {} queued, {} attached, scroll {:.0f} / {:.0f}.",
			cw->GetLogCount(), cw->RefContent().children.len,
			cw->GetScrollOffset(), cw->GetMaxScrollOffset()));
	});

	auto hw = xx::WeakFromThis(history.pointer);
	auto follow = historyCard->Make<xx::CheckBox>();
	follow->Init(20, { 20, -178 }, gg.a7, { 146, 42 }, true, Compact(gg.uiDefaults.checkBox)).SetText("Follow")
		.onValueChanged = [hw](int32_t value) { hw->SetAutoScroll(value != 0); };
	Action(*historyCard, { 184, -178 }, "Add", [this, hw, addLines, sequence = 20]() mutable {
		addLines(*hw, 5, sequence);
		SetStatus(hw->AtEnd() ? "LogView: following appended entries." : "LogView: history position preserved after append.");
	});
	Action(*historyCard, { 312, -178 }, "End", [hw] { hw->ScrollToEnd(); });
}
