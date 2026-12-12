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

内容使用 `ScrollView` 裁剪，坐标原点在内容左下。通过 `RefContent()` 设置滚动范围、滚动条等；内容控件的 z 以 `RefContent().z` 为基准。构建内容后调用 `BringToFront()`，会把所有子节点纳入窗口的 z 区间。窗口应作为同一个根节点的直接子节点。

未挂靠任务栏的窗口保持原有用法：`Minimize()` 保留标题栏，`Restore()` 恢复原有位置、大小和内容状态。`Maximize()` 覆盖实际 UI 视口，`root->Resize(scale)` 或 `window->RefreshLayout()` 会重新计算最大化区域。`SetTitle()` 更新标题，过长的文字自动截断。外观参数在 `Skin::window`。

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

通过 `SetTaskBar({})` 可以解除挂靠，也可以改挂到另一个任务栏。解除挂靠或任务栏销毁时，最小化窗口会重新显示为独立标题栏；普通尺寸、内容状态和最小化前的最大化状态仍可通过 `Restore()` 恢复。任务项过多时显示左右翻页按钮。

挂靠后，`Minimize()` 隐藏整个窗口，任务项仍保留。点击最小化窗口的任务项会恢复最小化前的普通或最大化状态；点击后台窗口的任务项将其置顶；再次点击当前窗口的任务项则最小化。最大化区域为任务栏上方的工作区，窗口的内容和控件状态始终保留。任务项按挂靠顺序靠左排列，活动窗口显示强调标记；外观参数在 `Skin::taskBar`。

`SetModal(true)` 自动最大化，并阻止其他 UI 接收鼠标、键盘焦点和滚轮。模态窗口的最小化按钮禁用；`Close()` 关闭并解除模态，嵌套模态按栈恢复。`SetModal(false)` 解除输入限制，`Restore()` 可恢复普通尺寸。`onResized` 可重排测试场景，`onClosed` 可响应关闭。

示例主菜单选择 **Window**，或运行 `examples_window.exe --ui-window`。测试 scene 默认打开两个挂靠任务栏的重叠窗口，各自带计数器、暂停复选框和动画。工具栏的 **New window** 新建挂靠窗口，**Standalone** 新建不挂靠的窗口，**Modal window** 打开模态窗口。可对比两种最小化行为；Esc 关闭最上层可见窗口。

从仓库根目录静默验证：

```powershell
python tests/phys/run_silent.py --exe cmake-build-debug/examples/window/examples_window.exe --log cmake-build-debug/ui-window-input.log -- --ui-input-smoke
python tests/phys/run_silent.py --exe cmake-build-debug/examples/window/examples_window.exe --log cmake-build-debug/ui-window-render.log -- --ui-window --sdr --seconds 3
```
