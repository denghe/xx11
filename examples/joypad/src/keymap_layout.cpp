#include "pch.h"
#include "game.h"
#include "keymap_layout.h"
#include <iomanip>
#include <sstream>

namespace {
    constexpr xx::RGBA8 ink{ 235, 242, 246, 255 };
    constexpr xx::RGBA8 muted{ 174, 192, 204, 255 };
    constexpr xx::RGBA8 accent{ 113, 222, 196, 255 };
    constexpr xx::RGBA8 accentSoft{ 77, 152, 141, 255 };
    constexpr xx::RGBA8 panel{ 25, 39, 53, 255 };
    constexpr float lineThickness = 5.f;

    void Add(std::vector<KeymapEntry>& out, std::string id, char32_t const* text,
        XY pos, XY anchor, float fontSize = 22, xx::RGBA8 color = ink) {
        out.push_back({ std::move(id), text, pos, anchor, fontSize, color, false, {} });
    }

    void AddLine(std::vector<KeymapEntry>& out, std::string id, char32_t const* text,
        XY pos, XY anchor, std::array<XY, 3> route, xx::RGBA8 color = ink) {
        out.push_back({ std::move(id), text, pos, anchor, 22, color, true,
            { route[0], route[1], route[2], pos } });
    }

    float GlyphWidth(char32_t c, float fontSize) {
        if (gg.font0) {
            if (auto* glyph = gg.font0->Get(c)) {
                return glyph->xadvance * fontSize / gg.font0->fontSize;
            }
        }
        return c < 128 ? fontSize * .5f : fontSize;
    }

    float TextWidth(std::u32string const& text, float fontSize) {
        float width{};
        for (auto c : text) width += GlyphWidth(c, fontSize);
        return width;
    }

    float WrapWidth(KeymapEntry const& entry) {
        if (entry.id.starts_with("dpad_")) return 520.f;
        if (entry.id == "footer") return 1100.f;
        if (entry.id == "title" || entry.id == "subtitle") return 480.f;
        return 300.f;
    }

    std::string Escape(std::string const& text) {
        std::string out;
        for (auto c : text) {
            switch (c) {
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
            }
        }
        return out;
    }

    bool Unescape(std::string const& text, std::string& out) {
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] != '\\') out += text[i];
            else {
                if (++i == text.size()) return false;
                switch (text[i]) {
                case '\\': out += '\\'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                default: return false;
                }
            }
        }
        return true;
    }

    bool DecodeText(std::string const& text, std::u32string& out) {
        // Validate before calling the engine decoder, which assumes complete UTF-8.
        for (size_t i = 0; i < text.size();) {
            auto lead = static_cast<uint8_t>(text[i]);
            size_t count{};
            uint32_t code{};
            if (lead < 0x80) { count = 1; code = lead; }
            else if (lead >= 0xc2 && lead <= 0xdf) { count = 2; code = lead & 0x1f; }
            else if (lead >= 0xe0 && lead <= 0xef) { count = 3; code = lead & 0x0f; }
            else if (lead >= 0xf0 && lead <= 0xf4) { count = 4; code = lead & 7; }
            else return false;
            if (i + count > text.size()) return false;
            for (size_t j = 1; j < count; ++j) {
                auto c = static_cast<uint8_t>(text[i + j]);
                if ((c & 0xc0) != 0x80) return false;
                code = (code << 6) | (c & 0x3f);
            }
            if ((count == 2 && code < 0x80) || (count == 3 && code < 0x800)
                || (count == 4 && code < 0x10000) || code > 0x10ffff
                || (code >= 0xd800 && code <= 0xdfff)) return false;
            out += static_cast<char32_t>(code);
            i += count;
        }
        return true;
    }

    std::vector<std::string> SplitTabs(std::string const& line) {
        std::vector<std::string> result;
        size_t begin{};
        for (;;) {
            auto end = line.find('\t', begin);
            result.emplace_back(line.substr(begin, end == std::string::npos ? end : end - begin));
            if (end == std::string::npos) return result;
            begin = end + 1;
        }
    }

    bool Number(std::string const& text, float& value) {
        auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc{} && end == text.data() + text.size() && std::isfinite(value);
    }

    void DrawSegment(XY a, XY b) {
        auto d = b - a;
        auto length = std::sqrt(d.Mag2());
        if (length < .01f) return;
        auto& dot = gg.tp_base.ui_dot;
        gg.Quad().Draw(dot.tex.pointer, dot.uvRect, (a + b) * .5f * gg.scale,
            { .5f, .5f }, { length * gg.scale, lineThickness * gg.scale },
            std::atan2(d.y, d.x), 1, accent);
    }
}

KeymapLayout MakeDefaultKeymapLayout() {
    KeymapLayout layout;
    auto& out = layout.entries;
    Add(out, "title", U"设置", { -590, 317 }, { 0, .5f }, 32);
    Add(out, "subtitle", U"手柄 / 键位说明", { -590, 273 }, { 0, .5f }, 22, muted);
    Add(out, "device", U"XBOX CONTROLLER", { 590, 316 }, { 1, .5f }, 22, muted);

    AddLine(out, "lt", U"LT  回正视角 / 锁定", { -590, 226 }, { 0, .5f },
        { XY{ -149, 115 }, XY{ -190, 164 }, XY{ -300, 226 } });
    AddLine(out, "lb", U"LB  符文能力", { -590, 186 }, { 0, .5f },
        { XY{ -143, 89 }, XY{ -205, 146 }, XY{ -300, 186 } });
    AddLine(out, "rt", U"RT  弓箭 / 射击", { 590, 226 }, { 1, .5f },
        { XY{ 149, 115 }, XY{ 190, 164 }, XY{ 300, 226 } });
    AddLine(out, "rb", U"RB  投掷", { 590, 186 }, { 1, .5f },
        { XY{ 143, 89 }, XY{ 205, 146 }, XY{ 300, 186 } });

    AddLine(out, "left_stick", U"左摇杆：移动", { -590, 64 }, { 0, .5f },
        { XY{ -157, -26 }, XY{ -240, -26 }, XY{ -300, 64 } });
    AddLine(out, "left_stick_sub", U"按下左摇杆：蹲下", { -590, 24 }, { 0, .5f },
        { XY{ -157, -26 }, XY{ -250, -52 }, XY{ -310, 24 } }, muted);
    AddLine(out, "right_stick", U"右摇杆：调整视角", { 590, -110 }, { 1, .5f },
        { XY{ 72, -97 }, XY{ 225, -130 }, XY{ 300, -110 } });
    AddLine(out, "right_stick_sub", U"按下右摇杆：望远镜模式", { 590, -150 }, { 1, .5f },
        { XY{ 72, -97 }, XY{ 225, -164 }, XY{ 300, -150 } }, muted);

    AddLine(out, "back", U"− 键：打开地图", { -40, -190 }, { 1, .5f },
        { XY{ -57, -11 }, XY{ -20, -80 }, XY{ -30, -170 } });
    AddLine(out, "start", U"＋ 键：打开菜单", { 40, -190 }, { 0, .5f },
        { XY{ 57, -11 }, XY{ 20, -80 }, XY{ 30, -170 } });

    AddLine(out, "y", U"Y 键：攻击", { 590, 146 }, { 1, .5f },
        { XY{ 155, 26 }, XY{ 250, 70 }, XY{ 310, 146 } });
    AddLine(out, "x", U"X 键：跳跃", { 590, 106 }, { 1, .5f },
        { XY{ 116, -7 }, XY{ 242, 22 }, XY{ 310, 106 } });
    AddLine(out, "b", U"B 键：取消 / 移动中技", { 590, 66 }, { 1, .5f },
        { XY{ 197, -7 }, XY{ 260, 0 }, XY{ 310, 66 } });
    AddLine(out, "a", U"A 键：确定", { 590, 26 }, { 1, .5f },
        { XY{ 155, -42 }, XY{ 245, -30 }, XY{ 310, 26 } });

    AddLine(out, "dpad_up", U"方向键上：选择符文", { -590, -236 }, { 0, .5f },
        { XY{ -78, -85 }, XY{ -220, -160 }, XY{ -300, -214 } });
    AddLine(out, "dpad_lr", U"方向键左 / 右：选择盾牌与武器", { -590, -274 }, { 0, .5f },
        { XY{ -78, -85 }, XY{ -250, -180 }, XY{ -280, -252 } }, muted);
    AddLine(out, "dpad_down", U"方向键下：吹口哨 / 召唤坐骑", { -590, -312 }, { 0, .5f },
        { XY{ -78, -85 }, XY{ -245, -150 }, XY{ -245, -312 } }, muted);
    AddLine(out, "sensitivity", U"摇杆灵敏度：默认", { 590, -236 }, { 1, .5f },
        { XY{ 72, -97 }, XY{ 250, -165 }, XY{ 300, -214 } });
    AddLine(out, "layout", U"按键布局可在设置中调整", { 590, -274 }, { 1, .5f },
        { XY{ 72, -97 }, XY{ 275, -165 }, XY{ 300, -252 } }, muted);
    Add(out, "footer", U"ESC  退出", { 590, -322 }, { 1, .5f }, 22, muted);
    for (auto& entry : out) AttachKeymapConnector(entry);
    return layout;
}

KeymapLayout& GetKeymapLayout() {
    static KeymapLayout layout = MakeDefaultKeymapLayout();
    return layout;
}

std::filesystem::path KeymapLayoutPath() {
    if (!gg.keymapLayoutFile.empty()) return gg.keymapLayoutFile;
    return std::filesystem::current_path() / "keymap_layout.txt";
}

std::vector<std::u32string> GetKeymapTextLines(KeymapEntry const& entry) {
    std::vector<std::u32string> lines(1);
    float width{};
    auto maxWidth = WrapWidth(entry);
    for (auto c : entry.text) {
        if (c == '\r') continue;
        if (c == '\n') {
            lines.emplace_back();
            width = 0;
            continue;
        }
        auto cw = GlyphWidth(c, entry.fontSize);
        if (width + cw > maxWidth && !lines.back().empty()) {
            lines.emplace_back();
            width = 0;
        }
        lines.back() += c;
        width += cw;
    }
    return lines;
}

float GetKeymapTextLineHeight(KeymapEntry const& entry) {
    auto height = gg.font0 ? gg.font0->lineHeight * entry.fontSize / gg.font0->fontSize : entry.fontSize;
    return height + 4.f;
}

XY GetKeymapTextSize(KeymapEntry const& entry) {
    auto lines = GetKeymapTextLines(entry);
    float width{};
    for (auto const& text : lines) width = std::max(width, TextWidth(text, entry.fontSize));
    auto height = gg.font0 ? gg.font0->lineHeight * entry.fontSize / gg.font0->fontSize : entry.fontSize;
    return { std::max(width, 12.f), height + (lines.size() - 1) * GetKeymapTextLineHeight(entry) };
}

void AttachKeymapConnector(KeymapEntry& entry) {
    if (!entry.hasLine) return;
    auto size = GetKeymapTextSize(entry);
    auto min = entry.textPos - size * entry.anchor;
    auto max = min + size;
    auto from = entry.points[2];
    auto center = (min + max) * .5f;
    auto d = from - center;
    // Meet the box boundary facing the incoming route, with a gap from glyphs.
    auto sx = std::abs(d.x) / (size.x * .5f + 8.f);
    auto sy = std::abs(d.y) / (size.y * .5f + 8.f);
    auto s = std::max(sx, sy);
    if (s > .001f) entry.points[3] = center + d / s;
    else entry.points[3] = { max.x + 8.f, center.y };
}

void MoveKeymapText(KeymapEntry& entry, XY delta) {
    entry.textPos += delta;
    AttachKeymapConnector(entry);
}

bool LoadKeymapLayout() {
    std::ifstream input(KeymapLayoutPath(), std::ios::binary);
    if (!input) return false;
    std::string line;
    if (!std::getline(input, line)) return false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    bool legacy = line == "KEYMAP_LAYOUT_V1";
    if (!legacy && line != "KEYMAP_LAYOUT_V2") return false;
    auto candidate = MakeDefaultKeymapLayout();
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        auto fields = SplitTabs(line);
        if (fields.size() != (legacy ? 14 : 16)) return false;
        auto it = std::find_if(candidate.entries.begin(), candidate.entries.end(),
            [&](auto const& entry) { return entry.id == fields[0]; });
        if (it == candidate.entries.end()) continue;
        auto& entry = *it;
        std::array<float, 14> values{};
        auto numberCount = legacy ? 12 : 14;
        for (int i = 0; i < numberCount; ++i) {
            if (!Number(fields[i + 1], values[i]) || std::abs(values[i]) > 100000) return false;
        }
        entry.textPos = { values[0], values[1] };
        entry.anchor = { std::clamp(values[2], 0.f, 1.f), std::clamp(values[3], 0.f, 1.f) };
        entry.fontSize = std::clamp(values[4], KeymapMinimumFontSize, 72.f);
        // IDs define connectors, so a corrupt file cannot silently remove one.
        for (size_t i = 0; i < 3; ++i) entry.points[i] = { values[6 + i * 2], values[7 + i * 2] };
        if (legacy) {
            auto oldEnd = entry.points[2];
            entry.points[2] = (entry.points[1] + oldEnd) * .5f;
            entry.text.clear();
            if (!DecodeText(fields[13], entry.text)) return false;
        }
        else {
            entry.points[3] = { values[12], values[13] };
            std::string text;
            if (!Unescape(fields[15], text)) return false;
            entry.text.clear();
            if (!DecodeText(text, entry.text)) return false;
        }
        AttachKeymapConnector(entry);
    }
    if (input.bad()) return false;
    GetKeymapLayout() = std::move(candidate);
    return true;
}

bool SaveKeymapLayout() {
    auto path = KeymapLayoutPath();
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    output << std::setprecision(std::numeric_limits<float>::max_digits10) << "KEYMAP_LAYOUT_V2\n";
    for (auto const& entry : GetKeymapLayout().entries) {
        output << entry.id << '\t' << entry.textPos.x << '\t' << entry.textPos.y << '\t'
            << entry.anchor.x << '\t' << entry.anchor.y << '\t' << entry.fontSize << '\t'
            << (entry.hasLine ? 1 : 0);
        for (auto const& p : entry.points) output << '\t' << p.x << '\t' << p.y;
        output << '\t' << Escape(xx::StringU32ToU8(entry.text)) << '\n';
    }
    output.flush();
    if (!output) return false;
    output.close();
    if (!output) return false;
#ifdef _WIN32
    // Keep the previous complete layout if the write or replacement fails.
    return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    return !error;
#endif
}

void DrawKeymapDecorations(bool showNodes) {
    auto& dot = gg.tp_base.ui_dot;
    gg.Quad().Draw(dot.tex.pointer, dot.uvRect, {}, { .5f, .5f },
        { 1240.f * gg.scale, 690.f * gg.scale }, 0, 1, panel);
    gg.Quad().Draw(dot.tex.pointer, dot.uvRect, XY{ 0, 256 } * gg.scale,
        { .5f, .5f }, { 1190.f * gg.scale, 2.f * gg.scale }, 0, 1, accentSoft);
    gg.Quad().DrawFrame(gg.tp_joykb.pics_xbox, XY{ 0, -10 } * gg.scale, { .22f * gg.scale });
    for (auto const& entry : GetKeymapLayout().entries) {
        if (!entry.hasLine) continue;
        for (size_t i = 0; i < 3; ++i) DrawSegment(entry.points[i], entry.points[i + 1]);
        // Cover joints so acute bends do not leave a gap between thick segments.
        for (auto const& p : entry.points) {
            gg.Quad().Draw(dot.tex.pointer, dot.uvRect, p * gg.scale,
                { .5f, .5f }, XY{ lineThickness } * gg.scale, 0, 1, accent);
        }
        if (showNodes) {
            for (auto const& p : entry.points) {
                gg.Quad().Draw(dot.tex.pointer, dot.uvRect, p * gg.scale,
                    { .5f, .5f }, { 12.f * gg.scale, 12.f * gg.scale }, 0, 1, accent);
                gg.Quad().Draw(dot.tex.pointer, dot.uvRect, p * gg.scale,
                    { .5f, .5f }, { 5.f * gg.scale, 5.f * gg.scale }, 0, 1, panel);
            }
        }
    }
}
