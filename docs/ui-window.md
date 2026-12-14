# Window

`xx::Window` 是 UI 内部窗口（系统窗口仍为 `xx::SystemWindow`）。左侧显示标题，右侧依次为最小化、最大化 / 还原、关闭按钮。可拖动标题栏，点击内容会将整个窗口置顶；同一个 UI 根节点下的窗口可以相互遮挡。

```cpp
auto root = xx::MakeShared<xx::Node>();
root->InitRoot(gg.scale);
auto window = root->Make<xx::Window>();
window->Init(100, { -320, 240 }, { 0, 1 }, { 640, 420 }, "Test scene");
auto label = window->MakeContent<xx::Label>();
label->Init(window->RefContent().z + 2, { 20, 40 }, 0, 24).SetText("Hello");
window->BringToFront();
// 渲染：gg.DrawNode(root);
```

内容使用 `ScrollView` 裁剪，坐标原点在内容左下。普通窗口的内容区最小高度为 32 个本地单位，标题栏和内容内边距另计。通过 `RefContent()` 设置滚动范围、滚动条等；内容控件的 z 以 `RefContent().z` 为基准。构建内容后调用 `BringToFront()`，会把所有子节点纳入窗口的 z 区间。窗口应作为同一个根节点的直接子节点。

`BringToFront()` 只提升目标窗口及其子节点，已经在最前时不会再次修改 z 或刷新布局。直接修改窗口的大小、位置或 `window->chrome` 中的布局参数后，使用 `RefreshLayout()` 刷新几何布局。

调用方确认所有绘制内容始终位于视口内时，可通过内容视口关闭 GPU 剪刀，省去该视口裁剪前后的强制提交批次和裁剪状态切换：

```cpp
window->RefContent().SetScissorEnabled(false);
// 恢复默认裁剪：window->RefContent().SetScissorEnabled();
```

`ScrollView` 默认启用剪刀。独立视口也使用同一接口，可通过 `IsScissorEnabled()` 查询。开关立即生效，`Init()`、`SetDefaults()` 和窗口尺寸变化均保留设置。关闭后仍保留输入的视口边界检查、节点可见性剔除、绘制顺序和滚动条。已有祖先剪刀仍生效，嵌套 `ScrollView` 按自身开关裁剪。调用方需确保滚动、缩放、布局变化后，内容连同描边等绘制范围仍不越界。此接口不会检测越界或自动重新开启剪刀。

未挂靠任务栏时，`Minimize()` 保留标题栏，`Restore()` 恢复原有位置、大小和内容状态。`Maximize()` 覆盖实际 UI 视口，`root->Resize(scale)` 或 `window->RefreshLayout()` 会重新计算最大化区域。`SetTitle()` 更新标题，过长的文字自动截断。

`Window::Init()` 的第六、七个参数分别默认为 `gg.uiDefaults.window` 和 `gg.uiDefaults.scrollView`。控件在初始化时复制所需参数。之后修改这两份配置只影响新窗口。对已有窗口调用 `window->SetDefaults(cfg)` 会立即刷新标题、按钮、背景和布局，并保留内容视口独立的滚动条配置。

窗口外框、标题栏背景和内容区背景由一个 `Scale9` 绘制，配置为 `WindowDefaults::background`（`S9Cfg`），可通过 `RefBackground()` 取得背景节点。标题文字、窗口按钮和内容控件独立绘制在背景上。`UIDefaults::FillSettings()` 默认使用传入的 `panel` 作为窗口背景。背景 Frame 为空时不绘制背景。内容 `ScrollView` 默认清空自身背景和背景边距，只使用滚动条配置。

`titleHeight` 是从窗口顶边起算的标题栏高度，最小为 24 个本地单位。`contentPaddings` 按上、右、下、左配置，上边距从标题栏下沿起算，其余三边从窗口边缘起算；负值按 0 处理。内容区尺寸为 `{窗口宽 - 左 - 右, 窗口高 - 标题栏高 - 上 - 下}`。`titlePaddings` 单独控制标题栏内部的留白，左侧留白定位标题文字，右侧留白定位按钮组。所有布局数值均为本地单位，与九宫格的切割和 `textureScale` 无关。

```cpp
auto cfg = gg.uiDefaults.window;
// 示例：128×128 的皮肤图。顶部 56px 包含标题栏与内容框上沿，底部保留 16px。
cfg.background = xx::S9Cfg{ windowFrame, 1, { 16, 56, 96, 56 } };
cfg.background.color = { 180, 210, 255, 255 }; // 背景着色与透明度。
cfg.colorplus = 1.2f; // 背景亮度，默认 1；不影响标题文字和按钮。
cfg.titleHeight = 44;
cfg.contentPaddings = { 12, 16, 16, 16 };
cfg.titlePaddings = { 4, 8, 4, 16 };
window->SetDefaults(cfg); // 对已初始化的窗口立即生效。
```

皮肤图的中间拉伸行应位于内容区中段，使标题栏与内容框上下圆角保留在固定区域。独立窗口最小化时，仍使用同一背景，缩小到标题栏高度；固定上下区域之和大于目标高度时，九宫格会压缩这些区域。旧的 `backgroundColor`、`borderColor`、`titleColor` 和 `borderWidth` 配置已由背景图片及上述布局参数替代。

Window 示例使用 `tp_base.ui_window_background_s9` 及图集导出的 `_scale9_ui_window_background_s9`，`textureScale = 1`、`titleHeight = 64`、`contentPaddings = {8, 24, 24, 24}`。该测试图的内部透明，背景场景会透出来。

通过 `SetChromeButtonsVisible(minimize, maximize, close)` 分别设置右上角三个按钮是否可见，默认全部显示。可以在 `Init()` 前配置，也可以在初始化后调用，立即更新布局。隐藏的按钮不绘制、不接收输入，其余按钮向右收拢，标题使用空出的宽度；`Minimize()`、`Maximize()`、`Restore()` 和 `Close()` 仍可由代码调用。

```cpp
window->SetChromeButtonsVisible(false, true, true); // 隐藏最小化按钮
window->SetChromeButtonsVisible(false, false, false); // 隐藏整个按钮群
window->SetChromeButtonsVisible(); // 恢复全部显示

// 只修改这个窗口的按钮图标，下一次绘制生效。
window->chrome.minimizeFrame = gg.tp_base.ui_window_min;
window->chrome.maximizeFrame = gg.tp_base.ui_window_max;
window->chrome.restoreFrame = gg.tp_base.ui_window_restore;
window->chrome.closeFrame = gg.tp_base.ui_window_close;
```

普通最小化、最大化、关闭按钮分别使用 `minimizeFrame`、`maximizeFrame`、`closeFrame`。已最小化窗口的最小化按钮，以及已最大化窗口的最大化按钮，使用 `restoreFrame`。对应 Frame 为空时继续使用原有线条绘制，可以只配置其中几个。用 `window->chrome.closeFrame = xx::Frame{};` 可恢复关闭按钮的默认绘制。Frame 在按钮中居中，保持图片原尺寸和宽高比，过大时缩小，悬停背景和禁用时的透明度效果仍然生效。

`xx::TaskBar` 模拟 Windows 11 靠左排列的任务栏，自动贴住实际 UI 视口底部。左侧 Start 图标仅占位，其后显示挂靠窗口的任务项；暂不包含 Start 菜单、系统托盘和时钟。它只管理 `xx::Window`，不操作系统窗口。

```cpp
auto taskBar = root->Make<xx::TaskBar>();
taskBar->Init(10000);
window->SetTaskBar(taskBar);
window->SetIcon(gg.tp_base.ui_gear); // 可选；不设置时使用通用窗口图标

// 解除挂靠，恢复独立窗口的用法。
// window->SetTaskBar({});
```

`Window` 通过 `Weak<TaskBar>` 挂靠，任务栏也只保留窗口的弱引用，不改变窗口的 `parent`、子节点或所有权。上例的任务栏和窗口都由 `root` 持有。关闭窗口后对应任务项移除；销毁任务栏不会连带销毁窗口。

窗口批量挂靠和置顶时，任务栏合并布局，在下一次 UI 自动更新时应用；需要立即读取任务按钮位置时可调用 `taskBar->RefreshLayout()`。置顶会立即提升任务栏的输入和绘制层级，并在更新时翻到活动窗口所在的任务页。窗口增删、启用状态、分页、停靠边、视口、缩放和皮肤布局参数变化后会刷新布局；无变化的帧只检查当前窗口状态，不重复计算按钮变换。隐藏和最小化的窗口保留任务项。

通过 `SetTaskBar({})` 可以解除挂靠，也可以改挂到另一个任务栏。解除挂靠或任务栏销毁时，最小化窗口会重新显示为独立标题栏；普通尺寸、内容状态和最小化前的最大化状态仍可通过 `Restore()` 恢复。任务项过多时显示左右翻页按钮。

挂靠后，`Minimize()` 隐藏整个窗口，任务项仍保留。点击最小化窗口的任务项会恢复最小化前的普通或最大化状态。点击后台窗口的任务项将其置顶，再次点击当前窗口的任务项则最小化。最大化区域为任务栏以外的工作区，窗口的内容和控件状态始终保留。任务项按挂靠顺序排列，活动窗口显示强调标记。任务栏初始化时从 `gg.uiDefaults.taskBar` 复制外观参数，也可以将 `TaskBarDefaults` 作为 `Init()` 的第二个参数传入。已有任务栏可直接修改 `taskBar->style` 或调用 `taskBar->SetDefaults(cfg)`。

`SetModal(true)` 自动最大化，并阻止其他 UI 接收鼠标、键盘焦点和滚轮。模态窗口的最小化按钮禁用；`Close()` 关闭并解除模态，嵌套模态按栈恢复。`SetModal(false)` 解除输入限制，`Restore()` 可恢复普通尺寸。`onResized` 可重排测试场景，`onClosed` 可响应关闭。

示例主菜单选择 **Window**，或运行 `examples_window.exe --ui-window`。测试 scene 默认打开两个挂靠任务栏的重叠窗口，各自带计数器、暂停复选框和动画。每个测试窗口内有 **Min**、**Max**、**Close** 三个复选框，分别控制右上角对应按钮的显示／隐藏；**Frame icons** 在图集 Frame 和默认线条绘制之间切换，只影响当前窗口，模态窗口也能切换。初始奇数编号窗口使用线条按钮，偶数编号窗口使用 Frame。

工具栏的 **New window** 新建挂靠窗口，**Standalone** 新建不挂靠的窗口，**Modal window** 打开模态窗口。**Empty window** 每次创建带随机标题的挂靠窗口，内容区不添加控件，初始内容高度为最小值 32（缩放为 1 时是 32px），可验证标题、最小化／最大化和关闭；**Reset** 同时清理普通及空窗口，重新打开两个测试窗口。Esc 关闭最上层可见窗口。

从仓库根目录静默验证：

```powershell
python tests/phys/run_silent.py --exe cmake-build-debug/examples/window/examples_window.exe --log cmake-build-debug/ui-window-input.log -- --ui-input-smoke
python tests/phys/run_silent.py --exe cmake-build-debug/examples/window/examples_window.exe --log cmake-build-debug/ui-window-render.log -- --ui-window --sdr --seconds 3
```
