#include "pch.h"
#include "game.h"
#include "keymap_controller.h"
#include "keymap_layout.h"
#include <iomanip>
#include <sstream>

namespace {
    constexpr xx::RGBA8 ink{ 235, 242, 246, 255 };
    constexpr xx::RGBA8 muted{ 174, 192, 204, 255 };
    constexpr xx::RGBA8 accent{ 113, 222, 196, 255 };
    constexpr xx::RGBA8 accentSoft{ 77, 152, 141, 255 };
    constexpr xx::RGBA8 panel{ 25, 39, 53, 255 };

    void Add(std::vector<KeymapEntry>& out, std::string id, char32_t const* text,
        XY pos, XY anchor, float fontSize = 22, xx::RGBA8 color = ink) {
        out.push_back({ std::move(id), text, pos, anchor, fontSize, color, false, {} });
    }

    void AddLine(std::vector<KeymapEntry>& out, std::string id, char32_t const* text,
        XY pos, XY anchor, std::array<XY, 2> route, xx::RGBA8 color = ink) {
        out.push_back({ std::move(id), text, pos, anchor, 22, color, true,
            { route[0], route[1], pos } });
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

    bool ColorChannel(std::string const& text, uint8_t& value) {
        int channel{};
        auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), channel);
        if (error != std::errc{} || end != text.data() + text.size() || channel < 0 || channel > 255) return false;
        value = static_cast<uint8_t>(channel);
        return true;
    }

    void DrawSegment(XY a, XY b, float width, xx::RGBA8 color) {
        auto d = b - a;
        auto length = std::sqrt(d.Mag2());
        if (length < .01f) return;
        auto& dot = gg.tp_base.ui_dot;
        gg.Quad().DrawFrame(dot, (a + b) * .5f * gg.scale,
            { length * gg.scale, width * gg.scale },
            std::atan2(d.y, d.x), 1, color);
    }
}

KeymapLayout MakeDefaultKeymapLayout() {
    KeymapLayout layout;
    auto& out = layout.entries;
    Add(out, "title", U"SETTINGS", { -590, 317 }, { 0, .5f }, 32);
    Add(out, "subtitle", U"KEYMAP", { -590, 273 }, { 0, .5f }, 22, muted);
    Add(out, "device", U"XBOX CONTROLLER", { 590, 316 }, { 1, .5f }, 22, muted);

    AddLine(out, "lt", U"LT", { -280.189575f, 185.622665f }, { 0, .5f },
        { XY{ -142.5849f, 126.320755f }, XY{ -200.377365f, 153.924545f } });
    AddLine(out, "lb", U"LB", { -338.679565f, 122.981323f }, { 0, .5f },
        { XY{ -156.584915f, 84.4716949f }, XY{ -239.622757f, 101.849052f } });
    AddLine(out, "rt", U"RT", { 258.302246f, 195.056625f }, { 1, .5f },
        { XY{ 144.094345f, 125.188683f }, XY{ 186.415207f, 155.433975f } });
    AddLine(out, "rb", U"RB", { 303.584961f, 126.754799f }, { 1, .5f },
        { XY{ 162.622635f, 85.603775f }, XY{ 225.283051f, 104.113235f } });

    AddLine(out, "left_stick", U"LS", { -335.661041f, 37.2075882f }, { 0, .5f },
        { XY{ -164.92453f, -22.2264156f }, XY{ -243.396255f, 6.26415634f } });
    AddLine(out, "right_stick", U"RS", { 142.077515f, -229.62262f }, { 1, .5f },
        { XY{ 81.8113251f, -110.584915f }, XY{ 102.641533f, -161.698074f } });

    AddLine(out, "back", U"BACK", { -62.8679352f, 196.188858f }, { 1, .5f },
        { XY{ -55, -1.88679242f }, XY{ -77.8490524f, 71.5660248f } });
    AddLine(out, "start", U"START", { 49.2075577f, 196.943466f }, { 0, .5f },
        { XY{ 57, -2.75471687f }, XY{ 77.6415176f, 68.6981125f } });

    AddLine(out, "y", U"Y", { 303.585297f, 54.3021507f }, { 1, .5f },
        { XY{ 171.981125f, 31.2830162f }, XY{ 227.73584f, 42.9811363f } });
    AddLine(out, "x", U"X", { 243.208145f, -201.92453f }, { 1, .5f },
        { XY{ 113.35849f, -18.6981125f }, XY{ 154.90564f, -111.358498f } });
    AddLine(out, "b", U"B", { 326.981812f, -46.452755f }, { 1, .5f },
        { XY{ 205.679245f, -13.4150934f }, XY{ 249.999954f, -26.8301754f } });
    AddLine(out, "a", U"A", { 297.547729f, -138.15094f }, { 1, .5f },
        { XY{ 164.811325f, -49.5471687f }, XY{ 221.69812f, -89.4717026f } });

    AddLine(out, "dpad_up", U"DPAD UP", { -372.26474f, -65.8113251f }, { 0, .5f },
        { XY{ -77.2452774f, -65 }, XY{ -193.96225f, -67.9622574f } });
    AddLine(out, "dpad_left", U"DPAD LEFT", { -393.925232f, -165.698395f }, { 0, .5f },
        { XY{ -103.000008f, -90.8490601f }, XY{ -205.6604f, -125.207512f } }, muted);
    AddLine(out, "dpad_right", U"DPAD RIGHT", { -111.661186f, -231.094589f }, { 0, .5f },
        { XY{ -52.1320763f, -90.8490601f }, XY{ -54.622654f, -150.981155f } }, muted);
    AddLine(out, "dpad_down", U"DPAD DOWN", { -296.036133f, -232.754807f }, { 0, .5f },
        { XY{ -76.8679276f, -112.924522f }, XY{ -154.433945f, -168.98114f } }, muted);
    Add(out, "footer", U"ESC", { 590, -322 }, { 1, .5f }, 22, muted);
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
    auto const& font = gg.defaultSkin->font;
    for (auto c : entry.text) {
        if (c == '\r') continue;
        if (c == '\n') {
            lines.emplace_back();
            width = 0;
            continue;
        }
        auto cw = font ? font->GlyphWidth(c, entry.fontSize) : entry.fontSize;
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
    auto const& font = gg.defaultSkin->font;
    auto height = font ? font->lineHeight * entry.fontSize / font->fontSize : entry.fontSize;
    return height + 4.f;
}

XY GetKeymapTextSize(KeymapEntry const& entry) {
    auto lines = GetKeymapTextLines(entry);
    auto const& font = gg.defaultSkin->font;
    float width{};
    for (auto const& text : lines) {
        auto lineWidth = font ? font->TextWidth(text, entry.fontSize) : text.size() * entry.fontSize;
        width = std::max(width, lineWidth);
    }
    auto height = font ? font->lineHeight * entry.fontSize / font->fontSize : entry.fontSize;
    return { std::max(width, 12.f), height + (lines.size() - 1) * GetKeymapTextLineHeight(entry) };
}

void AttachKeymapConnector(KeymapEntry& entry) {
    if (!entry.hasLine) return;
    auto size = GetKeymapTextSize(entry);
    auto min = entry.textPos - size * entry.anchor;
    auto max = min + size;
    auto from = entry.points[1];
    auto center = (min + max) * .5f;
    auto d = from - center;
    // Meet the box boundary facing the incoming route, with a gap from glyphs.
    auto sx = std::abs(d.x) / (size.x * .5f + 8.f);
    auto sy = std::abs(d.y) / (size.y * .5f + 8.f);
    auto s = std::max(sx, sy);
    if (s > .001f) entry.points[2] = center + d / s;
    else entry.points[2] = { max.x + 8.f, center.y };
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
    bool twoBends = line == "KEYMAP_LAYOUT_V2";
    bool hasStyle = line == "KEYMAP_LAYOUT_V4";
    if (!legacy && !twoBends && !hasStyle && line != "KEYMAP_LAYOUT_V3") return false;
    auto candidate = MakeDefaultKeymapLayout();
    if (hasStyle) {
        if (!std::getline(input, line)) return false;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto fields = SplitTabs(line);
        auto& color = candidate.lineColor;
        if (fields.size() != 6 || fields[0] != "STYLE"
            || !Number(fields[1], candidate.lineWidth)
            || candidate.lineWidth < KeymapMinimumLineWidth || candidate.lineWidth > KeymapMaximumLineWidth
            || !ColorChannel(fields[2], color.r) || !ColorChannel(fields[3], color.g)
            || !ColorChannel(fields[4], color.b) || !ColorChannel(fields[5], color.a)) return false;
    }
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        auto fields = SplitTabs(line);
        if (fields.size() != (twoBends ? 16 : 14)) return false;
        auto it = std::find_if(candidate.entries.begin(), candidate.entries.end(),
            [&](auto const& entry) { return entry.id == fields[0]; });
        if (it == candidate.entries.end()) continue;
        auto& entry = *it;
        std::array<float, 14> values{};
        auto numberCount = twoBends ? 14 : 12;
        for (int i = 0; i < numberCount; ++i) {
            if (!Number(fields[i + 1], values[i]) || std::abs(values[i]) > 100000) return false;
        }
        entry.textPos = { values[0], values[1] };
        entry.anchor = { std::clamp(values[2], 0.f, 1.f), std::clamp(values[3], 0.f, 1.f) };
        entry.fontSize = std::clamp(values[4], KeymapMinimumFontSize, 72.f);
        // IDs define connectors, so a corrupt file cannot silently remove one.
        entry.points[0] = { values[6], values[7] };
        // V1 and V2 stored further points; the bend beside the text survives
        // and the text attachment is recomputed below.
        entry.points[1] = twoBends ? XY{ values[10], values[11] } : XY{ values[8], values[9] };
        std::string text;
        if (legacy) text = fields[13];
        else if (!Unescape(fields[twoBends ? 15 : 13], text)) return false;
        entry.text.clear();
        if (!xx::StringU8ToU32(entry.text, text)) return false;
        AttachKeymapConnector(entry);
    }
    if (input.bad()) return false;
    GetKeymapLayout() = std::move(candidate);
    return true;
}

bool SaveKeymapLayout() {
    auto const& layout = GetKeymapLayout();
    if (!std::isfinite(layout.lineWidth) || layout.lineWidth < KeymapMinimumLineWidth
        || layout.lineWidth > KeymapMaximumLineWidth) return false;
    auto path = KeymapLayoutPath();
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    auto const& color = layout.lineColor;
    output << std::setprecision(std::numeric_limits<float>::max_digits10) << "KEYMAP_LAYOUT_V4\n"
        << "STYLE\t" << layout.lineWidth << '\t' << static_cast<int>(color.r) << '\t'
        << static_cast<int>(color.g) << '\t' << static_cast<int>(color.b) << '\t'
        << static_cast<int>(color.a) << '\n';
    for (auto const& entry : layout.entries) {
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
    gg.Quad().DrawFrame(dot, {},
        { 1240.f * gg.scale, 690.f * gg.scale }, 0, 1, panel);
    gg.Quad().DrawFrame(dot, XY{ 0, 256 } * gg.scale,
        { 1190.f * gg.scale, 2.f * gg.scale }, 0, 1, accentSoft);
    gg.Quad().DrawFrame(gg.tp_joykb.pics_xbox, XY{ 0, -10 } * gg.scale, { .22f * gg.scale });
    DrawKeymapControllerHighlights();
    auto const& layout = GetKeymapLayout();
    auto lineColor = xx::Premultiply(layout.lineColor, 1.f);
    for (auto const& entry : layout.entries) {
        if (!entry.HasVisibleLine()) continue;
        for (size_t i = 0; i + 1 < entry.points.size(); ++i) {
            DrawSegment(entry.points[i], entry.points[i + 1], layout.lineWidth, lineColor);
        }
        // Cover joints so acute bends do not leave a gap between thick segments.
        for (auto const& p : entry.points) {
            gg.Quad().DrawFrame(dot, p * gg.scale,
                XY{ layout.lineWidth } * gg.scale, 0, 1, lineColor);
        }
        if (showNodes) {
            for (auto const& p : entry.points) {
                gg.Quad().DrawFrame(dot, p * gg.scale,
                    { 12.f * gg.scale, 12.f * gg.scale }, 0, 1, accent);
                gg.Quad().DrawFrame(dot, p * gg.scale,
                    { 5.f * gg.scale, 5.f * gg.scale }, 0, 1, panel);
            }
        }
    }
}
