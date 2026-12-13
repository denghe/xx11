# UI 更新与绘制分离

布局、命中网格、虚拟条目挂载和焦点等必要状态在绘制前完成。后续根据 GPU 压力跳过 `Draw` 时，仍须执行更新及布局阶段；本次不包含 GPU 负载判定或跳帧策略。

正常帧的调用顺序为：

```text
BaseUpdate
  UpdateUI
    UpdateUILayout
    节点 Update
    UpdateUILayout
Game::Update
Console::Update
UpdateUILayout
Game::Draw
Console::Draw
```

鼠标、滚轮、按键及字符事件派发前也会同步布局。场景更新后再次同步，可保证当帧新增内容无需依赖一次绘制就进入命中检测。现有示例已将 `scene->Draw()` 移到独立的 `Game::Draw()`；自定义应用若仍在 `Update()` 中绘制，应做同样迁移。

`Node::Update()` 处理输入、动画和其他随时间推进的逻辑。`Node::UpdateLayout()` 同步布局及命中检测，不推进输入；需要此阶段的自定义节点调用 `TryRegisterLayoutUpdate()` 注册。`GameBase::UpdateUILayout()` 在没有渲染器时也可单独调用。修改节点变换后仍应按原接口调用 `FillTrans()` 或 `FillTransRecursive()`，布局同步不会自动检测所有公开字段的修改。只服务绘制的缓存，例如文本字形和选区的绘图数据，可以在 `Draw()` 中准备。

`FillTrans()` 先调用控件的 `ApplyLayout()`，再计算世界变换和边界，最后调用 `TransUpdate()`。每次刷新都会执行这一步，无需注册。控件可在 `ApplyLayout()` 中调整自身尺寸和子节点。初始化期间子节点可能尚未创建，访问前要先检查。避免在这里对自身调用 `FillTrans()` 或 `FillTransRecursive()`，否则会递归进入同一个布局函数。

滑条和复选框有两种初始化方式。原有的 `Init()` 会继续跟随共享的 `UIDefaults`（旧名 `Skin`）切换普通、高亮和禁用样式。自定义外观可参考 `examples/joypad/src/scene_settings.cpp` 中的 `slider` 和 `check`。

1. `BeginInit(...)` 建好子节点和默认层级。需要预设时，用 `SetDefaults(defaults.slider.normal)` 或 `SetDefaults(defaults.checkBox.normal)` 复制一次。
2. 通过 `RefXxx()` 配置子节点，用 `onFocusChanged` 处理焦点变化。刷新布局时，各子节点保留自定义的 `z`、颜色和样式。
3. `Commit()` 完成布局和命中注册，不触发数值变化回调。直接修改字体、字号或格式化函数后，可再次调用 `Commit()` 刷新。

滑条随数值更新滑块的横坐标、填充宽度和数值文本。填充条左端由 `RefFill().position.x` 决定，右端随滑块移动。数值标签使用 `valueToString` 返回的 UTF-8 文本，未指定字体时省略数值。滑条在悬停或直接按下获得焦点时才注册每帧更新。拖出范围时保持捕获，松开后若仍在控件内则继续悬停。失焦且拖动结束后，`Update()` 返回 1 注销。

复选框用 `RefText()`、`RefCheckMark()` 和 `RefBackground()` 设置文字、勾选图和底图。布局根据 `value` 选择 `icon0` 或 `icon1`，将图片等比缩放到 `RefCheckMark().size` 内。点击时先切换图片，再调用 `onValueChanged`。直接修改 `value` 后可调用 `FillTransRecursive()` 刷新，不触发回调。

布局使用独立的 `uiLayoutUpdates` 弱引用表，不受自动更新表注销或模态输入屏蔽影响：被模态窗口挡住的控件仍需保持布局有效。LogView 将离屏条目的自动更新、布局注册和输入一起挂起，条目重新进入可见窗口后恢复，避免布局阶段遍历全部历史内容。同步期间会检查注册槽是否仍有效，并阻止递归同步。

每次同步处理调用开始时的注册快照。自定义布局回调中新注册的节点会在后续同步中执行；需要在当前回调内立即读取其布局时，应直接同步该节点。

ScrollView 的滚动条布局和外观刷新已移到 `UpdateLayout()`。LogView 的 `Append()` 仍批量积累内容，在 `Update()` / `UpdateLayout()` 中同步可见窗口；若调用者在同一段代码里就要读取可见子节点，可显式调用 `Refresh()`。LogView 的 `Draw()` 只提交已经同步的内容。

Console 的 `Update()` 消费待处理日志、更新布局与可见条目并处理待设置焦点；`Draw()` 只绘制。`Frame()` 保留为依次执行这两个阶段的兼容入口。需要跳过绘制的调用方应分别调用两个阶段，并始终保留 `Update()`。

本次验证：Release / Debug 的 `--ui-input-smoke` 均为 724 项、0 失败，包含连续不调用 Draw、布局幂等性、惯性、命中与裁剪、模态、嵌套虚拟化、注册表回调变更及控制台更新。五个示例 Release 构建成功，70 个引擎源文件独立编译通过。窗口和聊天场景各静默运行 3 秒，snake UI 的 332 项检查通过。所有 EXE 均经 `tests/phys/run_silent.py` 在独立不可见桌面运行；日志为 `build/ui-layout-*.log`。
