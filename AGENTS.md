# 项目协作要求

本文件适用于整个仓库。后续会话执行项目任务时应遵守以下要求。

## Comments and notes

Write all new or updated comments and developer notes in English only. Do not include Chinese text in them. This applies throughout the repository, including source code, scripts, build files, configuration files, and documentation.

## Screenshot previews in replies

When sharing an updated screenshot, save it under a fresh filename that includes a content hash or a unique timestamp. Chat clients may cache previews by path. Never overwrite a previously shared image with different content. Verify that the image matches the latest tested build and link to the new file in the reply.

## EXE / GUI 测试必须静默执行

用户要求：测试不能弹出可见窗口或影响用户正在进行的操作。

- 默认在独立、不可见的 Win32 桌面运行 EXE / GUI 测试；不要切换用户的当前桌面。
- 不要在用户当前桌面显示测试窗口、抢焦点、移动鼠标或注入鼠标/键盘输入。只有用户明确要求可见交互测试时才可例外。
- 优先用日志、退出码、进程内控件回调和断言验证行为。需要图形验证时也应在隔离环境中完成。
- 不要仅依赖 `Start-Process -WindowStyle Hidden`：应用自身的 `ShowWindow` 可能使窗口重新显示。
- 测试进程应设置超时，结束后清理本次启动的进程和桌面资源。

现有启动器：`tests/phys/run_silent.py`。它通过 `CreateDesktopW` 和 `CreateProcessW` 在不可见的独立桌面运行程序，不切换桌面、不注入输入，并保存 stdout / stderr 日志。

在仓库根目录执行：

```powershell
# 验证 snake 控件回调，自动退出
python tests/phys/run_silent.py -- --snake-smoke --sdr

# 静默运行渲染循环 3 秒
python tests/phys/run_silent.py --log build/phys/render.log -- --snake --sdr --seconds 3

# 测试其他 EXE：-- 后为程序自身的参数
python tests/phys/run_silent.py --exe path/to/app.exe --log build/app-test.log --timeout 30 -- app-args
```

启动器默认 EXE 为 `build/phys/Release/examples_phys.exe`，默认日志为 `build/phys/silent.log`。返回被测程序的退出码；超时返回 `124`。
