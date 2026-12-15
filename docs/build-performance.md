# 编译时长调研

调研日期：2026-12-15。对象：`C:\Codes\xx11`，Release，Ninja，MSVC 14.52（VS 18），i7-14700K（20 核 / 28 线程）。

所有数字都是本机实测，包含 `vcvars64.bat` 和 Ninja 的固定开销； clean 构建前执行 `ninja -t clean`。除 split 对照外，对比构建均使用 `XX_DX_VERSION=11`、`XX_UNITY_BUILD=ON`，避免 DX 版本差异污染数据。

## 结论

1. **全量 clean build 约 36.9 s，不是主要痛点。** 其中 414 个 obj 的累计编译时间是 470.9 s，靠 28 路并行压到 35 s 左右；7 个 exe 的 LTCG 链接累计 54.9 s，是并行之后仍然明显的长尾。
2. **日常增量的大头不是编译，是 LTCG 链接。** 改一个 engine UI 文件，`xx.cpp` 重编约 6.6 s，剩下主要是每个 exe 重新做 `/LTCG`。单链接 `examples_window` 实测 7.4 s；关闭 LTCG 后只要 2.1 s。
3. **最有效的两个手段：只构建要跑的目标；开发循环使用 `XX_DEV_FAST=ON`。** 后者已落成 CMake 选项，默认关闭，不影响正式 Release。
4. **拆 TU 不是提速手段。** 当前 6 TU 的 clean 构建比 unity 慢约 6%，增量只快约 0.5 s，收益在噪声范围内。

## 实测数据

### 总览

| 场景 | unity + LTCG（默认） | `XX_DEV_FAST=ON` | 变化 |
|---|---:|---:|---:|
| clean，全部 target | **36.89 s** | **30.75 s** | **-16.6%** |
| clean，只构建 `examples_window` | 21.36 s | 22.26 s | +4.2% |
| 改 1 个 UI 文件，只构建 `examples_window` | 10.78 s | 7.89 s | **-26.8%** |
| 改 1 个 UI 文件，构建全部 target | 21.24 s | 7.77 s | **-63.4%** |
| 单独链接 `examples_window`（不重编） | 7.41 s | 2.13 s | **-71.3%** |

`XX_DEV_FAST` 的取舍很清楚：`/GL` 让编译阶段只生成 IL，编译本身更快，但把代码生成推迟到链接；关掉 `/GL` 和 `/LTCG` 后编译稍慢、链接快一个数量级。因此它适合“改一点、马上跑”的增量循环，不适合 clean 构建或最终性能包。

### 全量构建的成本分布

| 项目 | 数值 |
|---|---:|
| Ninja wall time | 34.92 s |
| 进程 wall time（含 vcvars） | 36.89 s |
| 总 edge 数 | 约 437 |
| 编译 obj 数 | 414 |
| 编译累计 CPU 时间 | 470.92 s |
| 7 个 exe 链接累计 CPU 时间 | 54.89 s |
| 11 个 lib 链接累计 CPU 时间 | 2.14 s |
| 并行加速比 | 约 13.5× |

单条最慢的 edge：

| 耗时 | 产物 |
|---:|---|
| 16.20 s | `examples/window/examples_window.exe` link |
| 12.84 s | `examples/phys/examples_phys.exe` link |
| 11.83 s | `capture.cpp.obj`（与 28 个编译任务竞争 CPU 时） |
| 10.55 s | `examples/meshing/examples_meshing.exe` link |
| 9.11 s | `examples/joypad/examples_joypad.exe` link |
| 6.73 s | `examples/window/src/main.cpp.obj` |
| 6.57 s | `CMakeFiles/xx.dir/src/xx.cpp.obj` |

链接在满负载下会被放大：单独链接 `examples_window` 约 7.4 s，全量构建时同一链接达到 16.2 s。这说明 LTCG 链接不仅本身贵，还会和编译争抢 CPU/内存。

### 增量构建

先恢复完整构建，再 touch `src/xx_ui_button.cpp`（只改时间戳，不改内容）：

| 操作 | wall time | 实际执行的 edge |
|---|---:|---|
| 只重建 `examples_window`，默认 LTCG | 10.78 s | `xx.cpp.obj` → `xx.lib` → `examples_window.exe` |
| 只重建 `examples_window`，`XX_DEV_FAST` | 7.89 s | 同上，无 `/GL`、`/LTCG` |
| 重建全部 target，默认 LTCG | 21.24 s | `xx.cpp.obj` → `xx.lib` → 6 个 exe 重新 LTCG |
| 重建全部 target，`XX_DEV_FAST` | 7.77 s | `xx.cpp.obj` → `xx.lib` → 6 个 exe 普通链接 |

只构建一个 example 相比构建全部，增量从 21.2 s 降到 10.8 s，接近减半。这是零风险、无需改代码的优化。

### split-TU 对照

`cmake-build-split`（`XX_UNITY_BUILD=OFF`，6 个 `tu_*.cpp`，同样 DX11）：

| 场景 | unity | split | 变化 |
|---|---:|---:|---:|
| clean，只构建 `examples_window` | 21.36 s | 22.62 s | +5.9% |
| 改 1 个 UI 文件，只构建 `examples_window` | 10.78 s | 10.30 s | -4.5% |

split 的 clean 更慢，因为 6 个 TU 都要重复解析 `xx.h` 头部链；增量只快 0.48 s，仍然被 LTCG 链接主导。旧文档里“split 约 8 s、unity 10.8 s”是更早的测量，当前项目新增了 example 和 LTCG 成本，不能直接套用。

### 固定开销

| 项目 | 时间 |
|---|---:|
| 新构建目录首次 CMake configure | 21.1 s |
| 已有目录 CMake re-run（改 CMakeLists 后） | 约 1.1 s（configure 0.8 s + generate 0.3 s） |
| 无工作可做的 Ninja 调用 | 约 1.8 s（含 vcvars 与 glob 检查） |

`file(GLOB ... CONFIGURE_DEPENDS)` 让每次构建都做一次 “Re-checking globbed directories”，约 0.5–0.8 s。它不是大头，但会抬高每一次高频增量的固定成本。

## 优化手段

### 1. 只构建要跑的目标（立即生效，零风险）

```powershell
# 不要默认构建 all；只构建当前要运行的 example
ninja -C cmake-build-release examples/window/examples_window.exe

# lab 更轻，只有 4 个 C++ TU
ninja -C cmake-build-release labs/pure_gpu_snake/labs_pure_gpu_snake.exe
```

实测：全量 clean 36.9 s → 单 example 21.4 s；增量全部 21.2 s → 单 example 10.8 s。

### 2. 开发循环使用 `XX_DEV_FAST=ON`（已落地）

`CMakeLists.txt` 新增：

```cmake
option(XX_DEV_FAST "Skip /GL and /LTCG for faster development links" OFF)
```

打开后，engine 和 example 都不再加 `/GL`，链接也不加 `/LTCG`。默认仍然是 OFF，正式 Release 行为不变。

建议单独建一个开发构建目录，不要和性能测试/发布目录混用：

```powershell
cmake -S . -B cmake-build-fast -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DXX_DEV_FAST=ON `
  -DXX_BUILD_EXAMPLES=ON `
  -DXX_BUILD_LABS=ON

ninja -C cmake-build-fast examples/window/examples_window.exe
```

实测收益：

- 改 1 个 UI 文件 + 单个 example：10.8 s → 7.9 s；
- 改 1 个 UI 文件 + 全部 target：21.2 s → 7.8 s；
- 单独链接：7.4 s → 2.1 s。

注意：这个构建没有跨 TU 内联，**不要用它做性能基准或对外发布**；需要最终性能时仍用默认 Release。

### 3. 不要为了编译速度拆 TU

当前数据不支持继续拆：

- clean 单 example：split 22.6 s，反而比 unity 21.4 s 慢；
- 增量单 example：split 10.3 s，只快 0.5 s；
- split 的 `xx.lib` 还会因为每个 TU 各存一份 IL 而明显变大。

如果将来要拆，先解决头部解析成本（PCH），否则 TU 越多，clean 越慢。

### 4. `/MP` 不是瓶颈

Ninja 的规则是“一个源文件一次 `cl.exe` 调用”，`/MP` 只在一次 `cl` 接收多个源文件时才并行。因此 Ninja 下 `/MP` 基本是空操作，不需要在这上面做实验，也不建议为此改构建系统。

### 5. 可继续验证的候选（未落地）

按预期收益排序：

1. **`/LTCG:incremental`**：保留 `/GL` 优化，尝试降低增量链接成本。需要单独构建目录做 A/B，确认不会退化成全量 LTCG。
2. **engine PCH**：examples 已有 PCH，engine 的 `xx.cpp` 没有。若 `xx.cpp` 单次编译仍长期在 6 s 以上，可以试 `target_precompile_headers(xx PRIVATE src/xx.h)`；代价是 PCH 维护和首次构建成本。
3. **去掉 `CONFIGURE_DEPENDS`**：改成显式头文件列表，省掉每次构建的 glob 检查。收益约 0.5–0.8 s/次，适合高频增量，但需要维护文件列表。
4. **ccache/sccache**：MSVC 可用，但本项目增量主要卡在 LTCG 链接，缓存编译产物收益有限；优先级低于 `XX_DEV_FAST`。

## 风险与注意事项

- `XX_DEV_FAST` 关闭了 `/GL`/`/LTCG`，生成代码可能与正式 Release 有性能差异；只用于开发迭代。
- 本次测试中 LTCG 链接出现过一次瞬时 `C1001`（`ufbx.c` 相关），重试后成功。若频繁遇到，优先用 `XX_DEV_FAST` 开发，正式构建再切回默认 Release。
- 所有时间都包含 `vcvars64.bat` 和 Ninja 固定开销（约 1.8 s 空转）；如果使用已加载 vcvars 的持久终端，绝对时间会略低，但相对结论不变。
- 构建目录状态会影响结果：只构建过一个 target 的目录不能当成全量基线。复测前先确认是否需要 `ninja -t clean`。

## 复现命令

```powershell
# 默认 Release（LTCG）
cmake -S . -B cmake-build-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DXX_BUILD_EXAMPLES=ON `
  -DXX_BUILD_LABS=ON
ninja -C cmake-build-release -t clean
ninja -C cmake-build-release

# 开发快速构建（无 LTCG）
cmake -S . -B cmake-build-fast -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DXX_DEV_FAST=ON `
  -DXX_BUILD_EXAMPLES=ON `
  -DXX_BUILD_LABS=ON
ninja -C cmake-build-fast examples/window/examples_window.exe

# 只测链接：先确保 lib 是最新的，再删 exe 单独链接
Remove-Item cmake-build-release\examples\window\examples_window.exe
ninja -C cmake-build-release examples/window/examples_window.exe
```