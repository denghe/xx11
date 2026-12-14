# LogView

`xx::LogView` 是独立实现的竖向日志控件，头文件为 `xx_ui_logview.h`，也可直接包含 `xx.h`。它没有内嵌 `ScrollView`：全部日志保存在 `xx::Queue<LogView::Entry>` 中，内容节点的 `children` 只挂载当前视口附近的日志，绘制由 `Scissor` 裁切。右侧竖向滚动条、滚轮和内容拖动均由控件自身处理。

```cpp
auto view = ui->Make<xx::LogView>();
view->Init(30, { 20, 300 }, { 0, 1 }, 1, { 600, 240 });
view->SetFont(font);
view->Text("Connected", 20, 28, xx::RGBA8_Green);
view->Text("A longer message wraps to the content width.", 20, 28);
```

每次 `Text`、`Image` 或 `Append` 增加一条日志，日志允许不同高度。默认最多保留 `100000` 条，超限时从队首淘汰旧日志。`Init()` 的第六个参数或 `SetMaxLogs()` 可以修改上限。

## 背景和滚动条

`Init()` 的第七个参数默认为 `gg.uiDefaults.scrollView`。初始化时，视图和滚动条各自复制需要的外观参数及状态回调。后续修改预设只影响新控件。要给已有视图应用新预设，可调用 `view->SetDefaults(cfg)`。

```cpp
auto cfg = gg.uiDefaults.scrollView;
cfg.scrollBarWidth = 12.f;
cfg.onLogStateChanged = [](xx::LogView& log, xx::UIState state) {
    log.SetColorplus(state == xx::UIState::Disabled ? .5f : 1.f);
};
cfg.onBarStateChanged = [](xx::ScrollBarBase& bar, xx::UIState state) {
    bar.SetColorplus(state == xx::UIState::Highlight ? 2.f : 1.f);
};
view->SetDefaults(cfg);
```

`LogView::SetColorplus()` 设置背景亮度。`ScrollBarBase::SetColorplus()` 设置相对于 `cfg.scrollBarColorplus` 的倍率，同时作用于滑轨和滑块。通过 `SetVerticalScrollBarEnabled()` 显式设置的宽度和通过 `SetVerticalScrollBarAlpha()` 设置的透明度优先于预设。

## 复用 Layouter 追加混合内容

`Append` 的回调接收一个已经初始化的 `Layouter`；回调返回后，LogView 自动结束布局并将整块内容作为一条日志入队。

```cpp
view->Append([&](xx::Layouter& layout) {
    layout.DefaultLineHeight(36)
        .Image(icon, { 24, 24 })
        .Text("  Download complete", 20)
        .EndLine()
        .Text("The next line belongs to the same log entry.", 18, 26);

    auto button = layout.target->Make<xx::LabelButton>();
    button->Init(31, {}, { 0, 1 }, 18).SetTextFTR("Open");
    button->onClicked = [] { /* Open the result. */ };
    layout.Append(*button);
});
```

也可追加已经初始化、没有父节点的自定义节点。设置正确的 `typeId` 后初始化节点，再交给 LogView；根节点的位置及锚点由日志布局管理，缩放与后代布局会保留。`Append` 的可选高度参数可给条目保留额外空间。

```cpp
auto image = xx::MakeShared<xx::Image>();
image->typeId = xx::Image::cTypeId;
image->Init(31, {}, { 0, 1 }, frame, { 120, 40 });
view->Append(std::move(image), 48);
```

## 滚动与批量追加

默认开启末尾跟随：处于底部时追加会继续显示最新日志；用户上翻阅读历史时，追加保持阅读位置。可用 `SetAutoScroll(false)` 关闭跟随，`ScrollToEnd()` 返回末尾。

```cpp
view->ScrollToTop();
view->ScrollTo(1200);           // 从保留内容顶部计算的本地距离
view->ScrollBy(80);
view->ScrollToEnd();
view->SetOverscan(64);         // 视口上下各预留的本地距离
view->SetMouseWheelSpeed(2);   // 滚轮速度倍率
view->SetVerticalScrollBarEnabled(true, 12);
view->SetVerticalScrollBarAlpha(0.8f);
```

鼠标悬停在视图上即可用 `PageUp` / `PageDown` 按一页滚动，`Home` / `End` 跳到首尾；移动到另一个滚动视图后，快捷键随悬停目标切换，无需点击。已有 `TextInput` 键盘焦点时，滚动视图不会抢占。内容拖动松开后默认继续惯性滚动，可用 `SetInertiaEnabled(false)` 关闭。

追加会批量延迟到 `Update` / `UpdateLayout` 更新可见窗口。需要立即读取内容节点时调用一次 `Refresh()`，无需每条追加后刷新。

```cpp
for (auto const& message : messages) view->Text(message, 18, 26);
view->Refresh();
auto retained = view->GetLogCount();
auto attached = view->RefContent().children.len;
view->ClearLogs();
```

控件用累计的双精度高度和二分查找定位窗口，滚动时只更新附近节点。离屏输入节点会退出命中检测，并暂停其自动更新。重新进入窗口时恢复。

条目入队后使用其测量高度。修改视口大小不会重新排版历史条目；需要按新宽度换行时，重新构建相应日志。不要直接改写 `RefContent().children` 或队列中的节点布局，应通过追加和清空接口管理日志。

窗口示例的 **UI Gallery → LogView** 页面提供文本追加、混合内容、十万条队列及历史跟随演示；十万条数据仅在点击 `Fill 100k` 时生成。
