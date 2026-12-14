#pragma once
#include "xx_ui_label.h"
#include "xx_ui_slider.h"

namespace example_ui {
	// Keep the readout live even when onChanged waits for release.
	struct ValueSlider : xx::Slider {
		std::function<std::string(double)> format;
		double displayedValue{ -1 };

		void ApplyLayout() override {
			Slider::ApplyLayout();
			if (children.len < 4 || displayedValue == value) return;
			auto& text = At<xx::Label>(3);
			text.AssignText(format(value));
			text.RebuildGlyphs();
			displayedValue = value;
		}
	};

	inline auto SliderRow(xx::Node& parent, int64_t z, xx::XY pos, xx::XY anchor, xx::XY size,
		xx::XY insets, double value, std::string_view caption, std::function<std::string(double)> format,
		xx::SliderDefaults const& cfg) {
		struct Row : ValueSlider {
			void ApplyLayout() override {
				ValueSlider::ApplyLayout();
				if (children.len < 4) return;
				auto brightness = RefThumb().s9.colorplus;
				At<xx::Label>(3).txt.colorplus = brightness;
				if (children.len > 4) At<xx::Label>(4).txt.colorplus = brightness;
			}
		};
		auto row = parent.Make<Row>();
		row->BeginInit(z, pos, anchor, size, value).SetDefaults(cfg);
		row->insetLeft = row->RefFill().position.x = insets.x;
		row->insetRight = insets.y;
		row->format = std::move(format);
		auto h = size.y - cfg.paddings.TopBottom();
		row->Make<xx::Label>()->Init(z + 1, { size.x - cfg.paddings.right, cfg.paddings.bottom }, { 1, 0 }, h);
		if (!caption.empty()) row->Make<xx::Label>()->Init(z + 1, cfg.paddings.LeftBottom(), 0, h).SetText(caption);
		row->Commit();
		return row;
	}
}
