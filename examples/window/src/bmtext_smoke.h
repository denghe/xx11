#pragma once

namespace bmtext_smoke {

    template<typename Check>
    void Run(xx::GameBase& game, Check&& check) {
        auto texture = xx::MakeShared<xx::GLTexture>();
        auto font = xx::MakeShared<xx::BMFont>();
        font->charArray.fill({});
        font->fontSize = 16;
        font->lineHeight = 20;
        font->charArray['A'] = { 1, 2, 6, 10, -1, 2, 8, 0, 0, texture.pointer };
        font->charMap[U'中'] = { 3, 4, 12, 16, 1, 3, 14, 0, 0, texture.pointer };

        xx::BMText t;
        t.SetFont(font).SetFontSize(16).SetText(u8"A中");
        check(t.text == U"A中" && t.chars.len == 2 && t.size == xx::XY{ 22, 20 }
            && t.glyphMin == xx::XY{ -1, -3 } && t.glyphMax == xx::XY{ 21, 13 },
            "BMText distinguishes line metrics from local glyph bounds");
        auto prefix = xx::BMText::Calc(16, 22, u8"A中A", *font);
        auto line = xx::BMText::Calc(16, 0, U"A中\r\nA", *font);
        auto missing = xx::BMText::Calc(16, 0, std::string_view("\xf0\x9f\x99\x82"), *font);
        check(prefix.width == t.size.x && prefix.len == 4 && prefix.lineEnd
            && line.width == t.size.x && line.len == 4 && line.lineEnd
            && missing.width == 16 && missing.len == 4 && !missing.lineEnd,
            "BMText Calc counts input units for wrapping, newlines and missing glyphs");

        // Capture one texture batch without binding a GPU pipeline.
        auto& q = game.shaderQuad;
        auto previousShader = game.shader;
        auto previousTexture = q.lastTexture;
        auto previousCount = q.count;
        game.shader = &q;
        q.count = 0;
        q.lastTexture = nullptr;
        t.pos = { 100, 200 };
        t.scale = { 2, 3 };
        t.SetColor({ 50, 60, 70, 160 }).SetColorplus(1.5f);
        t.Draw(.5f);
        check(q.count == 2 && q.data[0].pos == xx::XY{ 76, 164 } && q.data[1].pos == xx::XY{ 96, 161 }
            && q.data[0].color.a == 80 && q.data[1].colorplus == 1.5f && t.color.a == 160,
            "BMText applies centered anchor, nonuniform scale and alpha once");
        q.count = 0;
        t.radians = 1.57079633f;
        t.Draw();
        auto nearPoint = [](xx::XY a, xx::XY b) {
            return std::abs(a.x - b.x) < .001f && std::abs(a.y - b.y) < .001f;
        };
        check(q.count == 2 && nearPoint(q.data[0].pos, { 136, 176 }) && nearPoint(q.data[1].pos, { 139, 196 })
            && q.data[1].radians == t.radians && q.data[0].color.a == 160,
            "BMText rotates the whole line around the anchor without rebuilding glyphs");
        q.count = previousCount;
        q.lastTexture = previousTexture;
        game.shader = previousShader;

        t.SetFontSize(8);
        check(t.size == xx::XY{ 11, 10 } && t.glyphMin == xx::XY{ -.5f, -1.5f },
            "BMText rebuilds from the retained source after resizing");
        t.SetText(std::string_view{});
        check(t.text.empty() && t.chars.Empty() && t.size == xx::XY{} && t.glyphMin == t.glyphMax,
            "BMText accepts an empty view and resets glyph bounds");

        auto root = xx::MakeShared<xx::Node>();
        root->InitRoot(2);
        auto label = root->Make<xx::Label>();
        label->Init(1, { 10, 20 }, .5f, 16, xx::RGBA8_White, 1, font).SetText(u8"中A").SetFontSize(8);
        check(label->worldSize == xx::XY{ 22, 20 } && label->txt.pos == label->worldMinXY
            && label->txt.scale == label->worldScale && label->txt.anchor == xx::XY{},
            "Label measures before applying the node transform without a second anchor");
        label->Clear();
        check(label->worldSize == xx::XY{} && label->worldMinXY == label->worldMaxXY && label->txt.chars.Empty(),
            "Label Clear resets world bounds immediately");

        xx::Layouter layout;
        auto lines = root->Make<xx::Node>();
        layout.SetFont(font).InitBegin(lines, 1, 0, 0, 8).Text(u8"中A", 16).InitEnd();
        check(lines->children.len == 2 && lines->At<xx::Label>(0).txt.text == U"中"
            && lines->At<xx::Label>(1).txt.text == U"A", "Layouter consumes an oversized UTF-8 glyph in full");
        auto chars = root->Make<xx::Node>();
        layout.InitBegin(chars, 1, 0, 0, 100).Text<xx::Label, true>(u8"A中", 16).InitEnd();
        check(chars->children.len == 2 && chars->At<xx::Label>(1).txt.text == U"中",
            "Layouter character mode never splits UTF-8 bytes");
    }
}
