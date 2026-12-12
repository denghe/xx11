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

布局使用独立的 `uiLayoutUpdates` 弱引用表，不受自动更新表注销或模态输入屏蔽影响：被模态窗口挡住的控件仍需保持布局有效。LogView 将离屏条目的自动更新、布局注册和输入一起挂起，条目重新进入可见窗口后恢复，避免布局阶段遍历全部历史内容。同步期间会检查注册槽是否仍有效，并阻止递归同步。

每次同步处理调用开始时的注册快照。自定义布局回调中新注册的节点会在后续同步中执行；需要在当前回调内立即读取其布局时，应直接同步该节点。

ScrollView 的滚动条布局和外观刷新已移到 `UpdateLayout()`。LogView 的 `Append()` 仍批量积累内容，在 `Update()` / `UpdateLayout()` 中同步可见窗口；若调用者在同一段代码里就要读取可见子节点，可显式调用 `Refresh()`。LogView 的 `Draw()` 只提交已经同步的内容。

Console 的 `Update()` 消费待处理日志、更新布局与可见条目并处理待设置焦点；`Draw()` 只绘制。`Frame()` 保留为依次执行这两个阶段的兼容入口。需要跳过绘制的调用方应分别调用两个阶段，并始终保留 `Update()`。

本次验证：Release / Debug 的 `--ui-input-smoke` 均为 724 项、0 失败，包含连续不调用 Draw、布局幂等性、惯性、命中与裁剪、模态、嵌套虚拟化、注册表回调变更及控制台更新。五个示例 Release 构建成功，70 个引擎源文件独立编译通过。窗口和聊天场景各静默运行 3 秒，snake UI 的 332 项检查通过。所有 EXE 均经 `tests/phys/run_silent.py` 在独立不可见桌面运行；日志为 `build/ui-layout-*.log`。
