# UIWindow

`xx::UIWindow` 是 UI 内部窗口（系统窗口仍为 `xx::SystemWindow`）。左侧显示标题，右侧依次为最小化、最大化 / 还原、关闭按钮。可拖动标题栏，点击内容会将整个窗口置顶；同一个 UI 根节点下的窗口可以相互遮挡。

```cpp
auto root = xx::MakeShared<xx::Node>();
root->InitRoot(gg.scale);
auto window = root->Make<xx::UIWindow>();
window->Init(100, { -320, 240 }, { 0, 1 }, { 640, 420 }, "Test scene");
auto label = window->MakeContent<xx::Label>();
label->Init(window->RefContent().z + 2, { 20, 40 }, 0, 24).SetText("Hello");
window->BringToFront();
// 渲染：gg.DrawNode(root);
```

内容使用 `ScrollView` 裁剪，坐标原点在内容左下。通过 `RefContent()` 设置滚动范围、滚动条等；内容控件的 z 以 `RefContent().z` 为基准。构建内容后调用 `BringToFront()`，会把所有子节点纳入窗口的 z 区间。窗口应作为同一个根节点的直接子节点。

`Minimize()` 保留标题栏，`Restore()` 恢复原有位置、大小和内容状态。`Maximize()` 覆盖实际 UI 视口，`root->Resize(scale)` 或 `window->RefreshLayout()` 会重新计算全屏区域。`SetTitle()` 更新标题，过长的文字自动截断。外观参数在 `Skin::window`。

`SetModal(true)` 自动最大化，并阻止其他 UI 接收鼠标、键盘焦点和滚轮。模态窗口的最小化按钮禁用；`Close()` 关闭并解除模态，嵌套模态按栈恢复。`SetModal(false)` 解除输入限制，`Restore()` 可恢复普通尺寸。`onResized` 可重排测试场景，`onClosed` 可响应关闭。

示例主菜单选择 **UIWindow**，或运行 `examples_window.exe --ui-window`。测试 scene 默认打开两个重叠窗口，各自带计数器、暂停复选框和动画；工具栏可新建窗口或打开全屏模态，Esc 关闭最上层窗口。

从仓库根目录静默验证：

```powershell
python tests/phys/run_silent.py --exe cmake-build-debug/examples/window/examples_window.exe --log cmake-build-debug/ui-window-input.log -- --ui-input-smoke
python tests/phys/run_silent.py --exe examples/window/examples_window.exe --log cmake-build-debug/ui-window-render.log -- --ui-window --sdr --seconds 3
```
