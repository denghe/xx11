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

## 控件初始化和状态回调

`GameBase` 直接持有一份 `uiDefaults`，定义见 `include/xx_ui_defaults.h`。控件在初始化时复制所需的值、资源引用和回调。之后修改预设只影响新控件。下拉框和滚动视图会保留创建弹窗、列表项和滚动条所需的参数，因此传入的局部配置可以在初始化后销毁。下拉框的选中文字和列表项各自优先使用专用字体，缺省时依次采用局部配置的 `font` 和初始化时的 `gg.uiDefaults.font`。

`ButtonBase` 处理焦点、点击和拖动交接。`Button`、`LabelButton`、`CheckBox` 等分别持有对应类型的 `onStateChanged` 函数指针。判断一个节点是否属于按钮家族时使用 `IsBaseOf<xx::ButtonBase>()`。需要自己组织显示节点时，使用 `Button::BeginInit()`，添加子节点并设置回调，最后调用 `Commit()`。完整示例见 `examples/window/src/scene_ui_buttons.cpp` 的 `PlainButton`。

`Slider` 和 `CheckBox` 的 `Init(..., cfg)` 等价于 `BeginInit(...).SetDefaults(cfg).Commit()`。`LabelButton` 和 `Link` 在提交前还会写入初始文字。省略 `cfg` 时使用 `gg.uiDefaults` 中该控件的预设。已有控件可以通过 `SetDefaults(cfg).Commit()` 重新应用配置。

1. `BeginInit(...)` 建好子节点和默认层级，初始状态回调为空。可选的 `SetDefaults(cfg)` 一次性复制样式、资源引用和 `onStateChanged` 函数指针。
2. 通过 `RefXxx()` 配置子节点。需要自行控制亮度时，在 `SetDefaults()` 之后替换回调或将其设为 `nullptr`。自定义外观可参考 `examples/joypad/src/scene_settings.cpp` 中的 `slider` 和 `check`。
3. `Commit()` 首次应用当前外观，完成布局和命中注册，不触发数值变化回调。直接修改文字控件的字体或字号后，可再次调用该控件的 `Commit()` 刷新。

`UIDefaults::FillSettings<1.f, 3.5f, .5f>(...)` 将普通、高亮和禁用亮度编译进默认回调。可分别替换 `defaults.checkBox.onStateChanged` 和 `defaults.slider.onStateChanged`。回调签名为 `void(CheckBox&, UIState)` 或 `void(Slider&, UIState)`，可用无捕获 lambda。默认回调调用 `SetColorplus(v)` 更新内置子节点。

按钮在 `ApplyLayout()` 中判断状态。禁用时为 `UIState::Disabled`，否则 `focused`、`hovered`、`selected` 任一为真时为 `Highlight`，其余为 `Normal`。首次布局或重新应用配置后回调一次，此后只在有效状态变化时调用。修改 `selected` 或调用 `SetEnabledRecursive()` 后用 `FillTransRecursive()` 同步。回调在子节点刷新前执行，避免在回调里递归刷新控件本身。

### LabelButton

`Init()` 在字号或尺寸后接收初始文字，最后可选传入 `LabelButtonDefaults`。首次布局就会测量文字、同步背景尺寸并注册命中范围。初始文字为空时传 `""`，之后用 `SetTextFTR()` 修改文字。

```cpp
auto b = parent.Make<xx::LabelButton>();
b->Init(20, pos, gg.a7, 18, "Apply");
```

| 字号、尺寸和文字参数 | 布局 |
| --- | --- |
| `18, "Apply"` | 用 18 号字，宽高按文字和边距计算 |
| `{ 180, 48 }, "Apply"` | 固定宽高，字号为高度减去上下边距 |
| `{ 0, 48 }, "Apply"` | 高度固定为 48，宽度随文字变化 |
| `18, { 180, 0 }, "Apply", cfg` | 使用指定样式和 18 号字，固定宽度，按行高和边距计算高度 |

需要在首次布局前调整文字对齐方式或追加图标时，先调用 `BeginInit()`，完成配置后用 `SetTextFTR()` 写入文字并提交。后续改字会保留居中设置。

```cpp
auto b = parent.Make<xx::LabelButton>();
b->BeginInit(20, pos, gg.a7, { 180, 48 }).SetDefaults(gg.uiDefaults.labelButton);
auto& label = b->RefText();
label.anchor = gg.a5;
label.position = b->size * .5f;
label.txt.fontSize = 18;
b->SetTextFTR("Apply");
```

`SetTextFTR()` 写入文字后调用 `Commit()`，重新生成字形并刷新布局。普通悬停、禁用、改变颜色或移动父节点都会复用字形。

`SetPaddings({ top, right, bottom, left })` 同时设置文字起点和自动测量用的总边距。若初始化时省略字号，它还会按当前高度重新推导字号。调整后调用 `Commit()` 或 `SetTextFTR()`。若要手动居中，在设置边距后再修改 `RefText().position`。在状态回调中更换字体或改变字号时，只调用 `RefText().RebuildGlyphs()`，当前布局会使用新尺寸。

### Link

`Init()` 在字号后接收初始文字，最后可选传入 `LinkDefaults`。首次布局就按文字尺寸确定点击范围。初始文字为空时传 `""`，之后用 `SetTextFTR()` 改字并更新点击范围。

```cpp
auto link = parent.Make<xx::Link>();
link->Init(20, pos, gg.a7, 22, "Show details");
```

### 组合图标按钮

展示页 04 的 `ButtonWithIcon` 在 `Button` 下依次添加 `Scale9` 和 `Image`。`Button::size` 决定命中范围，背景位置为 `-border`，尺寸为 `size + border * 2`。改变按钮大小时，由组合方同步设置子节点的尺寸，再调用 `FillTransRecursive()`。

展示页 05 的 `LabelButtonWithIcon` 把图标放进文字左边距。高度固定为 44 时，上下各留 12，自动字号为 20。左边距 54 包含图标中心到左侧的距离 28、图标半宽 14 和文字间隙 12。

```cpp
auto b = parent.Make<xx::LabelButton>();
b->BeginInit(20, pos, gg.a7, { 0, 44 }).SetDefaults(gg.uiDefaults.labelButton)
    .SetPaddings({ 12, 18, 12, 54 });
b->Make<xx::Image>()->Init(21, { 28, 22 }, gg.a5, frame, { 28, 28 });
b->onStateChanged = [](xx::LabelButton& button, xx::UIState state) {
    using enum xx::UIState;
    auto v = state == Disabled ? .5f : state == Highlight ? 3.5f : 1.f;
    button.SetColorplus(v);
    button.At<xx::Image>(2).colorplus = v;
};
b->SetTextFTR("Save item");
```

`LabelButton` 的前两个子节点是文字和背景。`SetColorplus()` 更新这两项，回调再将相同亮度赋给追加的图标。替换贴图时设置 `image.frame` 后调用 `image.RebuildScale()`。若图标占用的宽度也改变，重新设置左边距，再提交布局。

### Slider

`Slider` 只创建填充条、滑块和背景三个子节点，分别用 `RefFill()`、`RefThumb()` 和 `RefBackground()` 访问，索引为 0、1、2。`Init()` 和 `BeginInit()` 接收整个命中区域的 `XY size`。旧接口的高度和三段宽度可换算为 `{ 左宽 + 条宽 + 右宽, 高度 }`。

```cpp
auto s = parent.Make<xx::Slider>();
s->Init(20, pos, gg.a7, { 200, 32 }, .5);
s->onChanged = [](double v) { /* 松手时提交变化 */ };
```

默认滑块中心从 0 移动到 `size.x`。`BeginInit()` 会把 `insetLeft` 和 `insetRight` 清零。要给滑块留边，在提交前设置这两个局部坐标边距，确保两者之和小于 `size.x`。点击边距内会取对应端点值。填充条从 `RefFill().position.x` 开始，默认起点为 0，可独立调整。`SliderDefaults::paddings` 的上下边距用于计算填充条和滑块的尺寸。

```cpp
auto row = parent.Make<xx::Slider>();
row->BeginInit(20, pos, gg.a7, { 240, 40 }, .5).SetDefaults(gg.uiDefaults.slider);
row->insetLeft = 80;
row->insetRight = 10;
row->RefFill().position.x = row->insetLeft;
row->Make<xx::Label>()->Init(21, { 8, 20 }, { 0, .5f }, 18).SetText("Speed");
row->Commit();
```

标题和数值文字由调用方添加、着色和更新。`SetValue(v).Commit()` 静默刷新，`SetValueEx(v)` 刷新后调用 `onChanged`。默认拖动时只更新布局，松手时提交变化。设置 `callbackWhenBlockMoving = true` 可在拖动中提交变化。需要实时显示数值、松手才提交时，可参照 `examples/common/slider_row.h` 的 `ValueSlider`，在派生类的 `ApplyLayout()` 中按值更新文字。

滑条在悬停或直接按下获得焦点时才注册每帧更新。拖出范围时保持捕获，松开后若仍在控件内则继续悬停。失焦且拖动结束后，`Update()` 返回 1 注销。

### CheckBox

`CheckBox` 内置一个 `Image`，通过 `RefCheckMark()` 访问第 0 个子节点。`Init()` 在初始勾选值后可选传入 `CheckBoxDefaults`，其中只有 `icon0`、`icon1`、`colorplus` 和 `onStateChanged`。`SetColorplus()` 只影响图标。

```cpp
auto box = parent.Make<xx::CheckBox>();
box->Init(20, pos, gg.a7, { 32, 32 }, true);
box->onValueChanged = [](bool checked) { /* 保存设置 */ };
```

默认图标区域与控件同大。需要整行可点击时，用 `BeginInit()` 指定命中区域，在 `Commit()` 前调整图标并按需添加文字、背景。旧代码中传给 `Init()` 的文字及 `RefText()`、`RefBackground()`、`SetText()` 的用法迁移到自行创建的子节点上。

```cpp
auto row = parent.Make<xx::CheckBox>();
row->BeginInit(20, pos, gg.a7, { 200, 48 }, true).SetDefaults(gg.uiDefaults.checkBox);
auto& mark = row->RefCheckMark();
mark.position = { 8, 8 };
mark.size = { 32, 32 };
row->Make<xx::Label>()->Init(21, { 48, 24 }, gg.a4, 20).SetText("Enabled");
row->Commit();
```

`SetValue(v)` 只写入值，随后调用 `FillTransRecursive()` 可静默刷新。`SetValueEx(v)` 立即按 `value` 选择图标并等比缩放到 `mark.size` 内，值发生变化时才调用 `onValueChanged(bool)`。`Click()` 在启用时切换勾选值，并在数值通知后调用可选的 `onClicked`。模拟点击请用 `Click()`。替换或清空 `onClicked` 不影响切换行为。

## 布局同步

布局使用独立的 `uiLayoutUpdates` 弱引用表，不受自动更新表注销或模态输入屏蔽影响：被模态窗口挡住的控件仍需保持布局有效。LogView 将离屏条目的自动更新、布局注册和输入一起挂起，条目重新进入可见窗口后恢复，避免布局阶段遍历全部历史内容。同步期间会检查注册槽是否仍有效，并阻止递归同步。

每次同步处理调用开始时的注册快照。自定义布局回调中新注册的节点会在后续同步中执行；需要在当前回调内立即读取其布局时，应直接同步该节点。

ScrollView 的滚动条布局和外观刷新已移到 `UpdateLayout()`。LogView 的 `Append()` 仍批量积累内容，在 `Update()` / `UpdateLayout()` 中同步可见窗口；若调用者在同一段代码里就要读取可见子节点，可显式调用 `Refresh()`。LogView 的 `Draw()` 只提交已经同步的内容。

Console 的 `Update()` 消费待处理日志、更新布局与可见条目并处理待设置焦点；`Draw()` 只绘制。`Frame()` 保留为依次执行这两个阶段的兼容入口。需要跳过绘制的调用方应分别调用两个阶段，并始终保留 `Update()`。

## 静默验证

在仓库根目录用独立不可见桌面运行测试。将路径中的 `Debug` 换为 `Release` 可检查发布版本。

```powershell
python tests/phys/run_silent.py --exe build/examples/window/Debug/examples_window.exe --log build/ui-input.log --timeout 50 -- --ui-input-smoke
```
