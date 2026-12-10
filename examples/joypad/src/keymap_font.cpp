#include "pch.h"
#include "keymap_font.h"

namespace {
    constexpr int emSize = 32;
    constexpr int cellSize = 64;
    constexpr int atlasSize = 1024;
    constexpr int cellsPerRow = atlasSize / cellSize;
    constexpr int cellsPerPage = cellsPerRow * cellsPerRow;

    struct Rasterizer {
        HDC dc{};
        HBITMAP bitmap{};
        HFONT font{};
        HGDIOBJ oldBitmap{}, oldFont{};
        uint32_t* pixels{};
        TEXTMETRICW metrics{};

        Rasterizer() {
            dc = CreateCompatibleDC(nullptr);
            if (!dc) Fail();
            font = CreateFontW(-emSize, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei");
            if (!font) Fail();
            oldFont = SelectObject(dc, font);
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = cellSize;
            info.bmiHeader.biHeight = -cellSize;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS,
                reinterpret_cast<void**>(&pixels), nullptr, 0);
            if (!bitmap || !pixels) Fail();
            oldBitmap = SelectObject(dc, bitmap);
            SetTextColor(dc, RGB(255, 255, 255));
            SetBkMode(dc, TRANSPARENT);
            SetTextAlign(dc, TA_LEFT | TA_TOP | TA_NOUPDATECP);
            if (!GetTextMetricsW(dc, &metrics) || metrics.tmHeight > cellSize) Fail();
        }

        void Clear() {
            if (oldBitmap) SelectObject(dc, oldBitmap);
            if (oldFont) SelectObject(dc, oldFont);
            if (bitmap) DeleteObject(bitmap);
            if (font) DeleteObject(font);
            if (dc) DeleteDC(dc);
            dc = nullptr;
            bitmap = nullptr;
            font = nullptr;
        }

        [[noreturn]] void Fail() {
            Clear();
            throw std::runtime_error("Cannot create the keymap TrueType font");
        }

        ~Rasterizer() { Clear(); }

        int Draw(char32_t codepoint) {
            wchar_t chars[2]{};
            auto count = 1;
            if (codepoint > 0xffff) {
                auto value = codepoint - 0x10000;
                chars[0] = static_cast<wchar_t>(0xd800 + (value >> 10));
                chars[1] = static_cast<wchar_t>(0xdc00 + (value & 0x3ff));
                count = 2;
            }
            else chars[0] = static_cast<wchar_t>(codepoint);
            SIZE extent{};
            if (!GetTextExtentPoint32W(dc, chars, count, &extent)) Fail();
            std::memset(pixels, 0, cellSize * cellSize * sizeof(uint32_t));
            // Two empty texels around the horizontal ink prevent neighboring
            // glyphs from bleeding through when the atlas is linearly sampled.
            if (!TextOutW(dc, 2, 0, chars, count)) Fail();
            GdiFlush();
            return std::clamp(static_cast<int>(extent.cx), 1, cellSize - 4);
        }
    };
}

xx::Shared<xx::BMFont> MakeKeymapFont() {
    Rasterizer rasterizer;
    auto font = xx::MakeShared<xx::BMFont>();
    font->charArray.fill({});
    font->fontSize = emSize;
    font->lineHeight = static_cast<uint16_t>(rasterizer.metrics.tmHeight);
    font->fullPath = "Windows / Microsoft YaHei Semibold (grayscale)";
    std::u32string seed;
    for (char32_t c = 32; c < 127; ++c) seed += c;
    seed += U"节点拖拽 修改文字 保存 返回 keymap 编辑布局 已保存 自动保存 保存失败 请重试 "
        U"文字与折点拖动后自动保存 点击输入框修改文字 Enter 保存 编辑器 设置 手柄 键位说明 "
        U"回正视角 锁定 符文能力 弓箭 射击 投掷 左摇杆 移动 按下 蹲下 右摇杆 调整视角 "
        U"望远镜模式 打开地图 打开菜单 攻击 跳跃 取消 移动中技 确定 方向键 选择 盾牌 武器 "
        U"吹口哨 召唤坐骑 灵敏度 默认 按键布局可在设置中调整 ：，。＋−";
    EnsureKeymapFontText(font, seed);
    return font;
}

void EnsureKeymapFontText(xx::Shared<xx::BMFont> const& font, std::u32string_view text) {
    if (!font) return;
    auto missing = false;
    for (auto c : text) {
        if (c >= 32 && c <= 0x10ffff && !(c >= 0xd800 && c <= 0xdfff)
            && !font->Get(c)) {
            missing = true;
            break;
        }
    }
    if (!missing) return;
    Rasterizer rasterizer;
    std::vector<uint8_t> rgba(cellSize * cellSize * 4);
    for (auto c : text) {
        if (c < 32 || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff) || font->Get(c)) continue;
        auto slot = font->charMap.size();
        auto page = slot / cellsPerPage;
        if (page > 255) throw std::runtime_error("Keymap font atlas is full");
        if (page == static_cast<size_t>(font->texs.len)) {
            std::vector<uint8_t> empty(atlasSize * atlasSize * 4);
            auto texture = xx::MakeShared<xx::GLTexture>();
            *texture = xx::LoadGLTexture(empty.data(), atlasSize, atlasSize, xx::GL_RGBA);
            texture->SetParm(xx::GL_LINEAR);
            font->texs.Emplace(std::move(texture));
        }
        auto advance = rasterizer.Draw(c);
        auto width = advance + 4;
        auto height = static_cast<int>(font->lineHeight);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                auto source = rasterizer.pixels[y * cellSize + x];
                auto coverage = static_cast<uint8_t>(std::max({ source & 255u,
                    (source >> 8) & 255u, (source >> 16) & 255u }));
                auto index = (y * width + x) * 4;
                // The engine uses premultiplied alpha blending.
                rgba[index] = rgba[index + 1] = rgba[index + 2] = rgba[index + 3] = coverage;
            }
        }
        auto localSlot = slot % cellsPerPage;
        auto x = static_cast<UINT>(localSlot % cellsPerRow * cellSize);
        auto y = static_cast<UINT>(localSlot / cellsPerRow * cellSize);
        D3D11_BOX box{ x, y, 0, x + static_cast<UINT>(width), y + static_cast<UINT>(height), 1 };
        auto texture = font->texs[static_cast<int32_t>(page)].pointer;
        xx::DX11GetContext()->UpdateSubresource(texture->texture.Get(), 0, &box,
            rgba.data(), width * 4, 0);
        xx::BMFontChar glyph{};
        glyph.x = static_cast<uint16_t>(x);
        glyph.y = static_cast<uint16_t>(y);
        glyph.width = static_cast<uint16_t>(width);
        glyph.height = static_cast<uint16_t>(height);
        glyph.xoffset = -2;
        glyph.xadvance = static_cast<int16_t>(advance);
        glyph.page = static_cast<uint8_t>(page);
        glyph.texId = texture;
        font->charMap[c] = glyph;
        if (c < 256) font->charArray[c] = glyph;
    }
}
