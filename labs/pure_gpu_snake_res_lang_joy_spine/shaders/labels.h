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
LABEL(4, EXIT_GAME, "Exit game", "\u9000\u51fa\u6e38\u620f")
LABEL(5, SPEED, "Speed", "移动速度")
LABEL(6, VOLUME, "Effects volume", "音效音量")
LABEL(7, MUSIC, "Music volume", "音乐音量")
LABEL(8, SAVE_FAILED, "Save failed", "保存失败")
LABEL(9, COPY_FAILED, "Copy failed", "复制失败")
LABEL(10, COPIED, "Copied", "已复制")
LABEL(11, PNG, "PNG saved", "已保存 PNG")
LABEL(12, JXR, "JXR saved", "已保存 JXR")
LABEL(13, SAFETY, "Safety mode", "安全模式")
LABEL(14, UNDO, "Rewind", "时光倒流")
LABEL(15, SOUND, "Sound", "声音")
LABEL(16, SHOT, "Screenshot", "截图")
LABEL(17, PAUSE, "Pause", "暂停")
LABEL(18, START, "Start", "开始")
LABEL(19, RETRY, "Retry", "重试")
LABEL(20, RESUME, "Resume", "继续")
LABEL(21, RESET, "Restart game", "\u91cd\u65b0\u5f00\u59cb\u6e38\u620f")
LABEL(22, FULL, "Fullscreen", "全屏")
LABEL(23, WINDOW, "Windowed", "窗口")
LABEL(24, SYNC, "VSync", "垂直同步")
LABEL(25, HDR, "HDR", "HDR")
LABEL(26, ON, "On", "开")
LABEL(27, OFF, "Off", "关")
LABEL(28, NA, "N/A", "不可用")
LABEL(29, PROMPT, "Press Space to start", "按 空格 开始")
LABEL(30, PAUSED, "Paused", "已暂停")
LABEL(31, LOST, "Game over", "游戏结束")
LABEL(32, WON, "You win", "胜利")
LABEL(33, SPACE, "Space", "空格")
LABEL(34, Q_KEY, "Q", "Q")
LABEL(35, UNDO_COUNT, "Steps left", "剩余步数")
LABEL(36, BACKSPACE, "Backspace", "Backspace")
LABEL(37, ESC, "Esc", "Esc")
LABEL(38, LEVEL, "Level", "等级")
LABEL(39, LV, "Lv.", "Lv.")
LABEL(40, EXIT_QUESTION, "Exit the game?", "\u786e\u5b9a\u9000\u51fa\u6e38\u620f\uff1f")
LABEL(41, CANCEL, "Cancel", "\u53d6\u6d88")
LABEL(42, YES_EXIT, "Exit", "\u9000\u51fa")
LABEL(43, EXIT_NOTE, "Your progress will be saved.", "\u6e38\u620f\u8fdb\u5ea6\u5c06\u81ea\u52a8\u4fdd\u5b58\u3002")
LABEL(44, DEFAULTS, "Restore defaults", "恢复默认值")
LABEL(45, CONFIRM, "Confirm", "\u786e\u8ba4")
LABEL(46, SELECT, "Select", "Select")
LABEL(47, ENTER, "Enter", "Enter")
LABEL(48, RESET_QUESTION, "Restart the game?", "\u786e\u5b9a\u91cd\u65b0\u5f00\u59cb\u6e38\u620f\uff1f")
LABEL(49, RESET_NOTE, "This clears your progress and rewind history.", "本局进度和时光倒流记录将被清空。")
LABEL(50, DEFAULTS_QUESTION, "Restore defaults?", "\u786e\u5b9a\u6062\u590d\u9ed8\u8ba4\u503c\uff1f")
LABEL(51, DEFAULTS_NOTE, "Reset all six sliders to their defaults.", "\u5c06\u5168\u90e8\u516d\u4e2a\u6ed1\u5757\u6062\u590d\u4e3a\u9ed8\u8ba4\u503c\u3002")
LABEL(52, RESTORE, "Restore", "\u6062\u590d")
LABEL(53, SPACE_KEY, "Space", "Space")
LABEL(54, GRASS, "Grass count", "\u82b1\u8349\u6570\u91cf")
LABEL(55, MENU, "Menu", "\u83dc\u5355")
LABEL(56, FREEZE, "Freeze", "\u7eaf\u6682\u505c")
LABEL(57, CLOSE_MENU, "Back", "\u5173\u95ed")
LABEL(58, GRASS_SCALE, "Grass scale", "\u82b1\u8349\u7f29\u653e")
LABEL(59, STAGE, "Stage", "\u5173\u5361")
LABEL(60, CLEARED, "Cleared", "\u901a\u5173")
LABEL(61, GRAND, "Grand finale", "\u5927\u7ed3\u5c40")
LABEL(62, CONGRATS, "Congratulations!", "\u606d\u559c\u901a\u5173\uff01")
LABEL(63, REPLAY, "Play again", "\u518d\u6765\u4e00\u5c40")
#undef LABEL
#ifdef __cplusplus
};
#endif
// Layout coordinates remain in 32 px units regardless of raster resolution.
static const unsigned int GLYPH_SCALE = 4, TILE_UNITS = 40;
static const unsigned int TILE_PX = TILE_UNITS * GLYPH_SCALE, ATLAS_COLS = 16;
static const unsigned int ATLAS_WIDTH = TILE_PX * ATLAS_COLS, LOOKUP_Y = TILE_PX * 16;
static const unsigned int ATLAS_HEIGHT = LOOKUP_Y + 160, ASCII_ROW = ATLAS_HEIGHT - 1;
#ifdef __cplusplus
} // namespace snake
#endif
