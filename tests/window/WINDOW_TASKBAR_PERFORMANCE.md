# Empty windows / TaskBar 性能对比

本轮定位了窗口上千之后点击 `Empty windows` 的卡顿，并消除了任务栏在没有变化时反复应用皮肤、布局和变换的工作。基线为本轮开始的工作区，已经包含此前的 ScrollView 悬停命中优化；这里测量的是新增的窗口置顶和任务栏优化。

## 原因及实现

`Empty windows` 的真实按钮回调每次调用 100 次 `SceneUIWindow::AddEmptyWindow()`。每个新窗口都会 `BringToFront()`；原实现先排序全部兄弟窗口，再逐个递归统计和移动 z、执行 `FillTransRecursive()`。即使新窗口本来就在最上面，也会重新布局所有旧窗口，其中包括标题转码、截断和字形刷新。窗口注册和置顶还会重复触发任务栏的完整布局。

现在置顶先检查窗口及内容的 z 范围：已经在最上面的窗口保持原有布局；需要提升时只移动目标窗口的子树。保留接近 int32 z 上限时的完整归一化，并在改动前检查范围。任务栏的 z 顺序即时更新，批量创建期间的按钮布局合并到后续更新。

任务栏记录布局状态，窗口注册、注销、状态通知、置顶、分页，以及视口、父变换、停靠方向、皮肤布局参数、显隐和启用状态变化时重新布局。由于 Node 字段允许外部直接写入，稳定帧仍检查实际窗口树和 z，避免缓存遗漏直接修改或非托管窗口；稳定帧不再对所有任务按钮调用皮肤布局和递归变换。这是减少重复布局，并未把任务栏检查变成 O(1)。

置顶后会自动显示活跃任务所在页；显式翻页可以查看其他任务。删除窗口后重新约束分页，避免末页变空。

## 5000 窗口测量

2026-12-13，本机 MSVC Release `/O2`、1280×800、SDR、AMD Radeon RX 9070。两版使用同一份基准源码，固定随机种子 `123456`；通过真实 `AddEmptyWindow()` 创建窗口，移除初始两个复杂演示窗口。所有 EXE 通过 `tests/phys/run_silent.py` 在独立、不可见的 Win32 桌面运行，应用在创建窗口前再次验证桌面名称。以下为最终顺序重跑的结果，两次运行均正常退出，退出码 0。

| 工作 | 优化前 / ms | 优化后 / ms |
| --- | ---: | ---: |
| 真实 `Empty windows` 回调，5000 → 5100 窗口 | 481.6712 | 33.3273 |
| 上述回调平均每个新窗口 | 4.8167 | 0.3333 |
| 回调后的首个 UI 更新，含延迟布局 | 1.1907 | 1.0183 |
| 5000 窗口稳定帧 UI 更新，鼠标在重叠区 | 1.4579 | 0.9490 |
| 鼠标移出窗口区的 UI 更新 | 1.2611 | 0.8024 |
| 跳过任务栏更新的 UI 更新 | 0.4873 | 0.4498 |
| 串行诊断帧时间，鼠标在重叠区 | 6.9430 | 6.5264 |

点击回调约快 **14.45 倍**，耗时减少 **93.08%**；稳定帧 UI 更新减少 **34.90%**。回调后的首帧单独计时，包含优化后合并执行的任务栏布局，避免把延迟工作遗漏在结果之外。回调测量保留实际应用的日志和状态文本更新。

每个稳定帧模式预热 3 帧、采样 16 帧。完整 CSV 还保留 100、1000、3000 窗口，以及跳过 ScrollView 更新、隐藏背景和隐藏标题的诊断模式。各模式调用引擎的 `UpdateUI()`；跳过更新的诊断模式在采样前一次性过滤自动更新注册，采样后恢复，过滤本身不计时。

两版 5000 窗口的主模式均为 35067 个绘制节点、1 次场景 draw call，鼠标位置包含在 227 个视图内，网格单元有 6750 个候选。顶点数从 935124 变为 935178：优化后任务栏显示活跃窗口所在末页，活跃任务多绘制一个圆角背景，恰为 9 个 quad × 6 = 54 个顶点。翻页箭头启用状态也随当前页改变，但只影响颜色和透明度，不改变本轮几何数量。这是任务栏分页行为的差异，所有窗口和内容保持一致。

本基准每帧 Flush 并等待 GPU 查询完成，不调用 Compose/Present，也不计入正常事件循环、控制台绘制和系统光标。因此 `serial_frame_ms` 是串行诊断时间，不能直接换算实际应用 FPS。短样本有运行间波动；任务栏开销的差值用于判断量级，不作为精确归因比例。

Release UI 回归已在独立不可见桌面通过：**693 项检查，0 失败**，覆盖窗口增删、置顶、显隐、分页、直接字段修改、任务栏生命周期及既有输入行为。日志为 `build/ui-window-benchmark/taskbar-input-smoke.log`。

窗口场景通过独立不可见桌面运行 `--ui-window --sdr --seconds 3`，正常退出，日志 `build/ui-window-benchmark/taskbar-render.log`。独立源文件语法检查 **70/70 通过**，TU 覆盖检查通过，日志 `standalone-taskbar.log`；最终边界调整后的两个源文件再次独立编译通过，日志 `standalone-taskbar-final.log`（均在 `build/ui-window-benchmark/`）。

## 复现及产物

在仓库根目录编译：

```powershell
python tests/window/build_ui_window_benchmark.py
```

保存各版本 EXE 后，分别使用以下形式运行。`after-taskbar` 替换为 `before-taskbar` 即为基线命令；务必顺序运行，避免两次性能测量互相争用资源。

```powershell
python tests/phys/run_silent.py --exe build/ui-window-benchmark/after-taskbar.exe --log build/ui-window-benchmark/after-taskbar-5000.log --timeout 180 -- C:/Codes/xx11/examples/window C:/Codes/xx11/build/ui-window-benchmark/after-taskbar-5000.csv 5000
```

产物均位于 `build/ui-window-benchmark/`：

- `before-taskbar.exe`、`after-taskbar.exe`：同一基准源码分别链接优化前后的引擎和示例。
- `before-taskbar-5000.csv`、`after-taskbar-5000.csv`：稳定帧分项数据。
- `before-taskbar-5000.creation.csv`、`after-taskbar-5000.creation.csv`：真实按钮回调和后续首帧数据。
- `before-taskbar-5000.log`、`after-taskbar-5000.log`：独立桌面验证、创建批次和原始测量日志。

基准源码为 `tests/window/ui_window_benchmark.cpp`。5000 窗口采样结束后，它通过按钮标签找到真实 `Empty windows` 的 `onClicked` 回调并直接调用；随后断言确实增加 100 个窗口且全部注册到任务栏。鼠标坐标只是进程内状态，测试不切换桌面，不注入操作系统鼠标或键盘输入。
