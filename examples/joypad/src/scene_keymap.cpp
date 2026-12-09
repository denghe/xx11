#include "pch.h"
#include "game.h"
#include "scene_keymap.h"

namespace {
    constexpr xx::RGBA8 ink{ 235, 242, 246, 255 };
    constexpr xx::RGBA8 muted{ 157, 174, 184, 255 };
    constexpr xx::RGBA8 accent{ 104, 212, 183, 255 };
    constexpr xx::RGBA8 accentSoft{ 77, 152, 141, 255 };
    constexpr xx::RGBA8 panel{ 25, 39, 53, 255 };

    void Label(xx::Node& root, int32_t z, XY pos, XY anchor, float size,
        xx::RGBA8 color, char32_t const* text) {
        root.Make<xx::Label>()->Init(z, pos, anchor, size, color).SetText(text);
    }
}

void SceneKeymap::Init() {
    ui.Emplace()->InitRoot(gg.scale);
    Label(*ui, 2, { -585, 350 }, { 0, 0.5f }, 34, ink, U"设置");
    Label(*ui, 2, { -585, 314 }, { 0, 0.5f }, 18, muted, U"手柄 / 键位说明");
    Label(*ui, 2, { 585, 350 }, { 1, 0.5f }, 16, muted, U"XBOX CONTROLLER");

    Label(*ui, 2, { -384, 300 }, { 1, 0.5f }, 18, ink, U"LT  回正视角 / 锁定");
    Label(*ui, 2, { -384, 262 }, { 1, 0.5f }, 18, ink, U"LB  符文能力");
    Label(*ui, 2, { 384, 300 }, { 0, 0.5f }, 18, ink, U"RT  弓箭 / 射击");
    Label(*ui, 2, { 384, 262 }, { 0, 0.5f }, 18, ink, U"RB  投掷");

    Label(*ui, 2, { -570, 110 }, { 0, 0.5f }, 17, ink, U"左摇杆：移动");
    Label(*ui, 2, { -570, 80 }, { 0, 0.5f }, 15, muted, U"按下左摇杆：蹲下");
    Label(*ui, 2, { 570, 110 }, { 1, 0.5f }, 17, ink, U"右摇杆：调整视角");
    Label(*ui, 2, { 570, 80 }, { 1, 0.5f }, 15, muted, U"按下右摇杆：望远镜模式");

    Label(*ui, 2, { -92, 153 }, { 1, 0.5f }, 15, ink, U"− 键：打开地图");
    Label(*ui, 2, { 92, 153 }, { 0, 0.5f }, 15, ink, U"＋ 键：打开菜单");

    Label(*ui, 2, { 520, 178 }, { 0, 0.5f }, 17, ink, U"Y 键：攻击");
    Label(*ui, 2, { 520, 138 }, { 0, 0.5f }, 17, ink, U"X 键：跳跃");
    Label(*ui, 2, { 520, 98 }, { 0, 0.5f }, 17, ink, U"B 键：取消 / 移动中技");
    Label(*ui, 2, { 520, 58 }, { 0, 0.5f }, 17, ink, U"A 键：确定");

    Label(*ui, 2, { -220, -276 }, { 0.5f, 0.5f }, 16, ink, U"方向键上：选择符文");
    Label(*ui, 2, { -220, -307 }, { 0.5f, 0.5f }, 15, muted, U"方向键左 / 右：选择盾牌与武器");
    Label(*ui, 2, { -220, -337 }, { 0.5f, 0.5f }, 15, muted, U"方向键下：吹口哨 / 召唤坐骑");
    Label(*ui, 2, { 220, -276 }, { 0.5f, 0.5f }, 16, ink, U"摇杆灵敏度：默认");
    Label(*ui, 2, { 220, -307 }, { 0.5f, 0.5f }, 15, muted, U"按键布局可在设置中调整");
    Label(*ui, 2, { 0, -366 }, { 0.5f, 0.5f }, 15, muted,
        U"按键布局可在设置中调整                              ESC  退出");
}

void SceneKeymap::Draw() {
    // The panel uses the packed 1x1 dot frame as a flat background. Draw it
    // first so the controller and its callouts remain crisp above it.
    gg.Quad().Draw(gg.tp_base.ui_dot.tex.pointer, gg.tp_base.ui_dot.uvRect,
        {}, { 0.5f, 0.5f }, { 1240.f * gg.scale, 730.f * gg.scale },
        0, 1, panel);
    gg.Quad().Draw(gg.tp_base.ui_dot.tex.pointer, gg.tp_base.ui_dot.uvRect,
        XY{ 0, 338 } * gg.scale, { 0.5f, 0.5f }, { 1240.f * gg.scale, 2.f * gg.scale },
        0, 1, accentSoft);

    // Draw the packed controller frame after the panel and before the callouts.
    gg.Quad().DrawFrame(gg.tp_joykb.pics_xbox, XY{ 0, -10 } * gg.scale, { 0.34f * gg.scale });

    auto& line = gg.Line();
    auto callout = [&](std::initializer_list<XY> points) {
        auto* out = line.Alloc(static_cast<int32_t>(points.size()));
        size_t i = 0;
        for (auto p : points) {
            out[i].x = p.x * gg.scale;
            out[i].y = p.y * gg.scale;
            reinterpret_cast<xx::RGBA8&>(out[i].r) = accent;
            ++i;
        }
        auto end = *std::prev(points.end());
        line.DrawCircle(end * gg.scale, 3.5f * gg.scale, {}, 12, accent);
    };

    callout({ { -230, 184 }, { -300, 234 }, { -384, 300 } });
    callout({ { -220, 143 }, { -300, 205 }, { -384, 262 } });
    callout({ { 230, 184 }, { 300, 234 }, { 384, 300 } });
    callout({ { 220, 143 }, { 300, 205 }, { 384, 262 } });
    callout({ { -228, -42 }, { -380, -4 }, { -570, 110 } });
    callout({ { 228, -42 }, { 380, -4 }, { 570, 110 } });
    callout({ { -58, 21 }, { -92, 75 }, { -92, 153 } });
    callout({ { 58, 21 }, { 92, 75 }, { 92, 153 } });
    callout({ { 207, 66 }, { 350, 118 }, { 520, 178 } });
    callout({ { 168, 16 }, { 360, 96 }, { 520, 138 } });
    callout({ { 268, 3 }, { 380, 57 }, { 520, 98 } });
    callout({ { 218, -45 }, { 382, 20 }, { 520, 58 } });
    callout({ { -110, -94 }, { -180, -188 }, { -220, -276 } });
    callout({ { 108, -94 }, { 180, -188 }, { 220, -276 } });

    // Labels are drawn last so the text stays readable where a leader line ends.
    gg.DrawNode(ui);
}

void SceneKeymap::OnResize(bool) {
    if (ui) ui->Resize(gg.scale);
}
