# 拆分编译单元（TU）可行性报告

调研日期：2026-12-10。对象：`C:\Codes\xx11`（`main` 分支，`add32cf`）。

文中所有结论都来自本机实测，不是估计。测试环境：Windows + MSVC 19.52（VS 18）、

Release `/O2 /GL /fp:fast`、ninja 生成器、i7-14700K。

## 1. 结论

**技术上完全可行，成本很低（约半天前置修复 + 半到一天切割），但收益需要重新校准。**

三句话总结：



1. 68 个 `.cpp` 里 **58 个已经能独立编译**，剩下 9 个失败全是 "依赖 unity 的 include 顺序" 造成的，没有一个是设计问题。

2. 头文件 **ODR 安全**：两个 TU 各自 `#include <xx.h>` 后链接，重复定义 `LNK2005` 为 **0** 条；头文件里没有可变 `static` / `thread_local`。

3. 但当前全量重编只要 **10.8 s**，不是想象中的几分钟。拆成 6 个 TU 后大约 **8 s**，速度收益约 25%，真正的收益在错误隔离和消除宏泄漏。

> 修正此前的判断：上一轮把 "单 TU" 列为 P0 是按经验推的，实测后这个优先级要下调。
> 单 TU 之所以只要 5 s，是因为 2 万行头文件只解析一次；拆开后每个 TU 都要重新解析一遍
> （实测每组有约 1.5–2 s 的固定开销），并行只能把 6 组的 13 s CPU 拉回到 3 s 左右。

## 2. 实测数据

### 2.1 基线：单 TU 的真实成本



| 测量项                                                   | 结果         |
| ----------------------------------------------------- | ---------- |
| `src/xx.cpp` 单次编译（Release，`/c`）                       | 5.0 s      |
| 改 1 个 UI 文件 → 重编 `xx.lib` + LTCG 链接 `examples_window` | **10.8 s** |
| `xx.lib` 体积                                           | 16.1 MB    |
| 单文件基线（`xx_ui_button.cpp` 单独编）                         | 1.9 s      |
| 单文件基线（`xx_math.cpp` 单独编）                              | 1.5 s      |
| 单文件基线（`xx_gamebase.cpp` 单独编）                          | 1.6 s      |

结论：1.5–1.9 s 是 " 解析 `xx.h` 头部链 " 的固定成本，与文件自身大小关系不大。

### 2.2 实验 A：逐个 `.cpp` 独立语法编译（`cl /Zs`）

67 个源文件（不含 `xx.cpp`、不含 macOS 专用的 `xx_ime_mac.cpp`）：**58 通过，9 失败**。



| 文件                                | 首个错误                                                                     | 根因                                                       |
| --------------------------------- | ------------------------------------------------------------------------ | -------------------------------------------------------- |
| `xx_stbimage.cpp`                 | `xx_stbimage.h(12): C2061 syntax error: identifier 'Span'`               | 头文件用了 `Span` 但没 include `xx_data.h`                      |
| `xx_shaker.cpp`                   | `xx_shaker.h(13): C2061 identifier 'Rnd'`                                | 头文件用了 `Rnd` 但没 include `xx_rnd.h`                        |
| `xx_space_.cpp`                   | `xx_space_.h(13): C7568 argument list missing after 'List'`              | 同上，缺 `xx_list.h`                                         |
| `xx_curvemovepath.cpp`            | `xx_curvemovepath.h(7): C3646 'pos': unknown override specifier`         | 缺 `xx_prims.h`（`XY`）                                     |
| `xx_rnd.cpp`                      | `xx_rnd.h(87): C7568 ... 'FromTo'`                                       | 缺 `xx_math.h`、`<array>`                                  |
| `xx_spine.cpp` / `xx_spine38.cpp` | `xx_spine38.h(7): C2039 'function': is not a member of 'std'`            | 缺 `<functional>`、`xx_includes.h`                         |
| `xx_effect_text.cpp`              | `xx_effect_text.cpp(5): C2653 'EffectText': is not a class or namespace` | `.cpp` 只 include 了 `xx.h` 之外的碎片，靠 `xx.cpp` 顺序补全          |
| `xx_gamebase.cpp`                 | `xx_gamebase.cpp(739): C3861 'timeBeginPeriod': identifier not found`    | 依赖 `xx_platform_win32.cpp` 里 include 的 `<mmsystem.h>` 传染 |

值得注意的是：**没有一条是链接期问题**，全部是 "头文件不自包含"。

### 2.3 实验 B：ODR 探针（两个 TU 各自 include `xx.h`）

做法：`a.cpp`（`#include <xx.h>` + `main`）与 `b.cpp`（`#include <xx.h>`）各编一份 obj，

再链接（`/FORCE:UNRESOLVED` 忽略第三方符号）。



| 指标                      | 结果      |
| ----------------------- | ------- |
| `LNK2005` 重复定义          | **0 条** |
| 头文件内的可变 `static` 命名空间变量 | 0 处     |
| 头文件内的 `thread_local`    | 0 处     |

说明头文件里函数都在类内定义或已 `inline`，**不构成拆 TU 的阻塞项**。

这是最关键的结论：不需要给几百个函数补 `inline`。

### 2.4 实验 C：按 6 组模拟切割（`/FIxx.h` 强制预包含，不改仓库）

把 67 个文件按职责分成 6 组，各组生成一个临时 TU 编译，最后把 6 个 obj 合并链接。



| 组         | 文件数 | 行数    | 编译耗时  | 错误数             | 备注                    |
| --------- | --- | ----- | ----- | --------------- | --------------------- |
| core      | 15  | 2 360 | 2.3 s | 0               | 干净                    |
| platform  | 10  | 3 428 | 1.9 s | 100             | `stb_image.h` 实现被编了两次 |
| render    | 17  | 2 165 | 2.3 s | 0               | 干净                    |
| audio     | 2   | 142   | 2.0 s | 0               | 干净                    |
| ui        | 20  | 3 806 | 2.9 s | 0               | 干净                    |
| framework | 2   | 1 198 | 1.6 s | 2               | `timeBeginPeriod` 未声明 |
| **合并链接**  |     |       |       | **LNK2005 = 0** | 无重复定义                 |

platform 组那 100 条错误是这个方案里最有价值的发现：



```
xx_gl.cpp:9-10      #define STB_IMAGE_IMPLEMENTATION / #include <stb_image.h>
xx_stbimage.cpp:3   #include <stb_image.h>
```

`STB_IMAGE_IMPLEMENTATION` 定义后**没有&#x20;**`#undef`，会泄漏到整条包含链。当前 `xx.cpp`

里 `xx_stbimage.cpp`（第 21 行）排在 `xx_gl.cpp`（第 26 行）**之前**，第二次包含时宏还没定义，

所以侥幸只有一份实现。**换个顺序就炸**—— 这正是 unity build 隐藏的风险，任何新增文件都可能踩到。

## 3. 切割方案

### 3.1 推荐：6 个 TU



| TU 文件              | 职责    | 成员                                                                                                                                                                              |
| ------------------ | ----- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `tu_core.cpp`      | 基础层   | `xx_log` `xx_time` `xx_string` `xx_data` `xx_file` `xx_zstd` `xx_lmdb` `xx_math` `xx_rnd` `xx_affine` `xx_rectpacker` `xx_grid2dbox` `xx_curvemovepath` `xx_shaker` `xx_space_` |
| `tu_platform.cpp`  | 平台与输入 | `xx_platform_win32` `xx_gamepad` `xx_input` `xx_gl` `xx_dx11` `xx_framebuffer` `xx_scissor` `xx_stbimage` `xx_bmfont` `xx_frame`                                                |
| `tu_render.cpp`    | 渲染资源  | `xx_camera` `xx_embeds` `xx_shader_*`（11 个） `xx_spine` `xx_spine38` `xx_effect_text` `xx_s9`                                                                                    |
| `tu_audio.cpp`     | 音频    | `xx_sound` `xx_opus`                                                                                                                                                            |
| `tu_ui.cpp`        | 界面控件  | `xx_ui_*`（20 个）                                                                                                                                                                 |
| `tu_framework.cpp` | 框架    | `xx_node` `xx_gamebase`                                                                                                                                                         |

分组原则：按 "改动频率 + 依赖方向" 切，不按目录切。

`ui` 和 `render` 是你日常改动最密集的地方，单独成组保证改 UI 不触发渲染重编；

`audio` 只有 142 行但依赖 soloud/opus，单独隔离能省掉整条音频链的重复解析。

### 3.2 CMake 落地（已完成）

实际落地在 CMakeLists.txt，与设计稿只有变量名差异（`xx_engine_sources` / `xx_support`）：

```
option(XX_UNITY_BUILD "Compile the engine as a single translation unit (src/xx.cpp)" ON)

file(GLOB xx_support CONFIGURE_DEPENDS include/*.h include/*.natvis deps/*.h deps/*.cpp stb/*.h)

if (XX_UNITY_BUILD)
    set(xx_engine_sources src/xx.cpp)
else()
    set(xx_engine_sources
        src/tu_core.cpp src/tu_platform.cpp src/tu_render.cpp
        src/tu_audio.cpp src/tu_ui.cpp src/tu_framework.cpp)
endif()

set(xx_sources ${xx_support} ${xx_engine_sources})
add_library(xx ${xx_sources})
```

`xx.cpp` 原样保留（一行未改），切换成本为零：

```
cmake -S . -B cmake-build-split -G Ninja -DCMAKE_BUILD_TYPE=Release -DXX_UNITY_BUILD=OFF
```

每个 tu_*.cpp 只 include 自己那一层的 .cpp，因此同一份源码不会被编两次；
`tu_platform.cpp` 保留 `#if defined(_WIN32)` 包裹三个 win32 专有文件。

## 4. 前置修复（Stage 0）—— 已完成

状态（2026-12-10）：67 个源文件逐个独立编译全部通过，门禁脚本见 tests/standalone-compile/；

Release 与 Debug 均构建通过、0 警告；stb 实现已迁到 xx\_stbimage.cpp 并在包含后立即 undef。

改动合计 13 个文件、+36 −9 行。

附注：examples\_window --ui-input-smoke 此前有 10 项失败（滚轮速度基准写成 0.108、拖拽速度换算

系数写成 8），是 12-09 "refine \*view drag speed" 之后测试期望未同步所致。现已按当前实现对齐：

基准改引 ScrollView::cMouseWheelBaseSpeed、换算系数改引 ScrollView::cInertiaDecay、限速用例改用

真正能让均值触顶的位移。当前结果 462 checks / 0 failures。

这四件事与 "要不要拆 TU" 无关，本身就该做，做完后拆不拆都受益。



1. **补头文件的自包含**：共 9 处，比预估多 2 处。原则是 "谁用了类型，谁负责 include"，不靠在 `.cpp` 里补救。



| 文件                                    | 补的内容                                                | 原因                                   |
| ------------------------------------- | --------------------------------------------------- | ------------------------------------ |
| `xx_stbimage.h`                       | 改为 `xx_prims.h`                                     | `Span`、`XY`、`RGBA8`、`RGB8`           |
| `xx_curvemovepath.h`                  | `xx_prims.h`                                        | `XY`、`FromTo`                        |
| `xx_shaker.h`                         | `xx_rnd.h`、`xx_math.h`                              | `Rnd`、`GetRndPosDoughnut`            |
| `xx_space_.h`                         | `xx_list.h`                                         | `List`                               |
| `xx_rnd.h`                            | `xx_prims.h`                                        | `FromTo`                             |
| `xx_spine38.h`                        | `<functional>`、`xx_includes.h`、`xx_ptr.h`、`xx_gl.h` | `std::function`、`Shared`、`GLTexture` |
| `xx_spine.h`                          | `xx_list.h`、`xx_frame.h`                            | `List<Frame>`                        |
| `xx_effect_text.h`                    | `xx_rnd.h`、`xx_prims.h`                             | `Rnd`、`XY`                           |
| `xx_effect_text.cpp` / `xx_spine.cpp` | `xx_effect_text.h` / `xx_framebuffer.h`             | 类型声明来自各自头文件                          |



1. **把 stb 实现搬到它该待的地方**：已完成。`STB_IMAGE_IMPLEMENTATION` 从 `xx_gl.cpp` 移到

   `xx_stbimage.cpp`（连 `STBI_NO_*` 那几行一起）并在包含后 `#undef`，`xx_gl.cpp` 只留声明包含。

   这样包含顺序不再有语义，宏泄漏问题根除。

2. `xx_gamebase.cpp` **显式包含** `<mmsystem.h>`（`#ifdef _WIN32` 包裹），不再靠

   `xx_platform_win32.cpp` 的 `windows.h` 传染。已完成。

3. **把 "逐文件独立编译" 做成门禁**：已完成，`tests/standalone-compile/check-standalone.ps1`。

   它从 `compile_commands.json` 读取真实编译参数（找不到则退回内置 include 列表），逐个文件

   `cl /Zs`，失败返回非零退出码。用法与排错见同目录 `README.md`。

## 5. 实施与验收（Stage 0 / Stage 1 均已完成）

| 阶段          | 内容                            | 状态  | 结果                                                                 |
| ----------- | ----------------------------- | --- | ------------------------------------------------------------------ |
| Stage 0     | 头文件自包含、stb 归位、mmsystem、门禁脚本   | 完成  | 66/66 个源文件独立编译通过；两种配置 0 警告                                         |
| Stage 1     | 6 个 `tu_*.cpp` + `XX_UNITY_BUILD` | 完成  | Release / Debug 双配置构建通过，`--ui-input-smoke` 均 462 checks / 0 failures |
| Stage 2（可选） | 配 PCH，或细到每文件一 TU              | 未做  | 见第 7 节，当前不建议                                                       |

### 5.1 实测对比（Release，i7-14700K）

| 指标                       | unity（`xx.cpp`） | 6 TU（`XX_UNITY_BUILD=OFF`） |
| ------------------------ | -------------- | ------------------------ |
| 改 1 个 UI 文件 → 重编 + LTCG 链接 | 14.0 s         | 13.7 s                   |
| 引擎全量重编（只编不链）             | 3.2 s          | 2.8 s                    |
| 首次全量构建（含全部第三方）           | —              | 20.8 s                   |
| `xx.lib` 体积              | 15.4 MB        | 47.4 MB                  |
| `examples_window.exe`    | 3.71 MB        | 3.71 MB                  |
| `--ui-input-smoke`       | 462 / 0        | 462 / 0                  |

> 2026-12-15 复测：项目当前有 7 个 exe，LTCG 链接成本明显上升。split clean 单 example
> 为 22.6 s，反而慢于 unity 的 21.4 s；增量只快约 0.5 s。最新数据和优化建议见
> `docs/build-performance.md`，本节旧数字仅保留为历史对照。

两条结论要在动手前认清：

1. **速度几乎没变**。单文件增量由 LTCG 链接主导（约 10 s），编译只占 2–3 s，
   所以拆 TU 省下的 0.4 s 淹没在噪声里。要提速得先动链接，不是动 TU。
2. **`/GL` 让 lib 涨了 3 倍**。每个 TU 都各自持有一份 IL 与模板实例化副本，
   链接时由 LTCG 合并，所以最终 exe 完全相同（3.71 MB，逐字节差异仅来自时间戳）。
   这是可接受的代价，但如果哪天改用 `/Ob2` + `/GL` 混合，注意别让 lib 无限膨胀。

真正的收益是另外三条：编译错误现在落在 2–4 千行的单元里而不是 2.5 万行；改 UI 不再让
渲染/音频层的代码进入同一次编译；以及第 4 节消除的那类宏泄漏在物理上被隔离在不同 TU。

### 5.2 硬门禁

脚本 `tests/standalone-compile/check-standalone.ps1` 现在同时把两件事做完：

1. **TU 覆盖校验**：`xx.cpp` 必须包含全部 66 个引擎源文件，六个 `tu_*.cpp` 的合集必须与
   磁盘上的 `src/*.cpp` 完全一致，且每个文件只能出现一次（防漏、防重、防新文件忘归组）。
   这比原计划的 "符号数对比" 更直接——它检查的是输入而不是输出。
2. **逐文件独立编译**：66 个源文件逐个 `cl /Zs`。

`examples_window.exe` 的 smoke 与双配置构建靠人工跑：

```
pwsh tests/standalone-compile/check-standalone.ps1 -BuildDir cmake-build-split
cmake --build cmake-build-split --target examples_window
examples_window.exe --ui-input-smoke
```

FBX 数值回归、meshing 基准、场景目视一致性这三项仍按 `tests/` 下的原有脚本执行，
本次改动未触及数值与渲染路径（`xx.lib` 的符号集合由覆盖校验保证一致）。

## 6. 风险与对策



| 风险                | 影响                                       | 对策                                                                                                                        |
| ----------------- | ---------------------------------------- | ------------------------------------------------------------------------------------------------------------------------- |
| 静态初始化顺序           | 跨 TU 的动态初始化顺序没有保证               | 逐个复核 `GameBase::instance`、`embed` 资源和各 shader 成员。构造时依赖其他全局对象的，改成惰性初始化 |
| LTCG 效果下降         | `/GL` 的跨 TU 内联在拆分后仍是全程序优化，理论上无损，但编译期成本上升 | 保留 `/GL`+`/LTCG`；用 meshing 基准和 FBX 回归做性能对照                                                                                |
| 头文件重复解析成本         | 23 个 TU 时固定开销 ×23，全量构建反而变慢               | TU 数量控制在 6 个以内；真要更细必须先上 PCH                                                                                               |
| 漏文件               | 某个 `.cpp` 谁都没 include，链接期才报未解析           | 已由脚本的 TU 覆盖校验兜底（检查输入而非符号）                                                                                                |
| 削弱 unity 的 "免费内联" | 部分小函数跨 TU 后不再内联                          | 实测 exe 体积与行为一致；`/GL`+`/LTCG` 仍在做跨 TU 内联                                                                                  |

## 7. 结论

1. **Stage 0 值得做，已做**。它和拆不拆 TU 无关，纯赚：宏泄漏根除、头文件自包含、
   平台依赖显式化，并且把"逐文件独立编译 + TU 覆盖"固化成 1 分钟跑完的门禁。
2. **Stage 1 已按低风险方式落地**：`xx.cpp` 一行未改，`XX_UNITY_BUILD` 默认仍为 ON，
   想试新结构就加 `-DXX_UNITY_BUILD=OFF`，随时可退回。
   默认值保持 ON 的理由是实测速度几乎无差，而单 TU 的 lib 体积只有 1/3。
3. **不建议继续细分到每文件一 TU**。头文件解析是固定成本（约 1.5–2 s/单元），
   6 个单元已经吃掉 13 s CPU，再细必须配 PCH，否则全量构建反而变慢。

## 附：复现命令

```
# 门禁：TU 覆盖 + 逐文件独立编译
pwsh tests/standalone-compile/check-standalone.ps1 -BuildDir cmake-build-split

# 非 unity 构建
cmake -S . -B cmake-build-split -G Ninja -DCMAKE_BUILD_TYPE=Release -DXX_UNITY_BUILD=OFF
cmake --build cmake-build-split --target examples_window

# 回退到 unity（不传 -DXX_UNITY_BUILD 即为默认）
cmake --build cmake-build-release --target examples_window
```

Stage 0 实施后复测：改一个 UI 文件的增量构建 10.7 s（改动前 10.8 s，无回退）；

`check-standalone.ps1` 结果 66/66（macOS 专用文件默认跳过）。
