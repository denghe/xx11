#pragma once
// One row per localized label. IDs index the lookup rows in the runtime atlas.
#ifdef __cplusplus
#include <string_view>
namespace snake {
struct Label { unsigned id; std::wstring_view english, chinese; };
#define LABEL(id, name, en, zh) {id, L##en, L##zh},
inline constexpr Label labels[] = {
#else
#define LABEL(id, name, en, zh) static const uint TXT_##name = id;
#endif
LABEL(0, LENGTH, "Length", "蛇身长度")
LABEL(1, SCORE, "Score", "得分")
LABEL(2, BEST, "Best", "最高分")
LABEL(3, SCENE, "Brightness", "画面亮度")
LABEL(4, GLOW, "Apple glow radius", "苹果光晕半径")
LABEL(5, SPEED, "Speed", "移动速度")
LABEL(6, VOLUME, "Effects volume", "音效音量")
LABEL(7, MUSIC, "Music volume", "音乐音量")
LABEL(8, SAVE_FAILED, "Save failed", "保存失败")
LABEL(9, COPY_FAILED, "Copy failed", "复制失败")
LABEL(10, COPIED, "Copied", "已复制")
LABEL(11, PNG, "PNG saved", "已保存 PNG")
LABEL(12, JXR, "JXR saved", "已保存 JXR")
LABEL(13, SAFETY, "Safety mode", "安全模式")
LABEL(14, UNDO, "Undo", "回滚")
LABEL(15, SOUND, "Sound", "声音")
LABEL(16, SHOT, "Screenshot", "截图")
LABEL(17, PAUSE, "Pause", "暂停")
LABEL(18, START, "Start", "开始")
LABEL(19, RETRY, "Retry", "重试")
LABEL(20, RESUME, "Resume", "继续")
LABEL(21, RESET, "Reset", "重置")
LABEL(22, FULL, "Fullscreen", "全屏")
LABEL(23, WINDOW, "Windowed", "窗口")
LABEL(24, SYNC, "VSync", "垂直同步")
LABEL(25, HDR, "HDR", "HDR")
LABEL(26, EXIT, "Exit", "退出")
LABEL(27, ON, "On", "开")
LABEL(28, OFF, "Off", "关")
LABEL(29, NA, "N/A", "不可用")
LABEL(30, PROMPT, "Space or move to start", "按空格键或移动键开始")
LABEL(31, PAUSED, "Paused", "已暂停")
LABEL(32, LOST, "Game over", "游戏结束")
LABEL(33, WON, "You win", "胜利")
LABEL(34, CONTINUE, "Press Space to resume", "按空格键继续")
LABEL(35, AGAIN, "Press Space to retry", "按空格键重试")
LABEL(36, FPS, "FPS", "帧率")
LABEL(37, BACKSPACE, "Backspace", "Backspace")
LABEL(38, SPACE, "Space", "Space")
LABEL(39, ESC, "Esc", "Esc")
LABEL(40, LEVEL, "Level", "等级")
LABEL(41, LV, "Lv.", "Lv.")
LABEL(42, FLOW, "Prism speed", "幻彩流动速度")
LABEL(43, AURA, "Snake glow", "蛇身光晕亮度")
LABEL(44, PREVIEW, "Preview level", "预览等级")
LABEL(45, GLOW_POWER, "Apple glow brightness", "苹果光晕亮度")
LABEL(46, SAFE_CONTINUE, "Space or move to resume", "按空格键或移动键继续")
LABEL(47, DEFAULTS, "Restore slider defaults", "恢复滑杆默认值")
#undef LABEL
#ifdef __cplusplus
};
#endif
// Layout coordinates remain in 32 px units regardless of raster resolution.
static const unsigned int GLYPH_SCALE = 4, TILE_UNITS = 40;
static const unsigned int TILE_PX = TILE_UNITS * GLYPH_SCALE, ATLAS_COLS = 16;
static const unsigned int ATLAS_WIDTH = TILE_PX * ATLAS_COLS, LOOKUP_Y = TILE_PX * 16;
static const unsigned int ATLAS_HEIGHT = LOOKUP_Y + 98, ASCII_ROW = ATLAS_HEIGHT - 1;
#ifdef __cplusplus
} // namespace snake
#endif
