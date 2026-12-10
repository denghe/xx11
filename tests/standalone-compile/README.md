# 独立编译与 TU 覆盖检查

两项构建卫生检查，一个脚本跑完：

1. **TU 覆盖**：`xx.cpp`（unity 入口）必须包含全部引擎源文件；六个 `tu_*.cpp`
   （`XX_UNITY_BUILD=OFF` 时使用）的合集必须与 `src/*.cpp` 完全一致，且每个文件只出现一次。
   新增或删除引擎源文件却忘记归组时，这里会直接报出文件名。
2. **逐文件独立编译**：每个 `src/*.cpp` 能否**单独**通过编译，针对"头文件不自包含"这类退化——
   某个 `.cpp` 能编过，只是因为它前面的文件刚好 include 了它需要的头。

`xx.cpp` 与 `tu_*.cpp` 是聚合文件，只 include 其他 `.cpp`，因此不参与第二项检查（它们的成员被逐个检查）。

## 用法

```powershell
# 在仓库根目录
pwsh tests/standalone-compile/check-standalone.ps1

# 指定构建目录（用于读取 compile_commands.json 里的真实编译参数）
pwsh tests/standalone-compile/check-standalone.ps1 -BuildDir cmake-build-split

# 只跑独立编译，跳过 TU 覆盖校验
pwsh tests/standalone-compile/check-standalone.ps1 -SkipTuCoverage

# 顺便检查 macOS 专用文件
pwsh tests/standalone-compile/check-standalone.ps1 -IncludeMac
```

退出码：`0` 全部通过；`1` 有文件失败或 TU 归组不一致；`2` 环境准备失败（找不到 cl.exe 或 vcvars）。

## 它怎么取编译参数

1. 优先读 `-BuildDir`（默认依次尝试 `cmake-build-debug`、`cmake-build-release`、`build`）
   下的 `compile_commands.json`，取 `src/xx.cpp` 那条记录，去掉 `-c`、`-Fo`、`-Fd`、`/GL`、
   `-showIncludes`、`/MP` 等与单文件语法检查无关的开关，加上 `/Zs`（只做语法检查，不产出 obj）。
2. 找不到 `compile_commands.json` 时退回脚本内置的 include 列表（与本仓库 CMake 保持一致）。

所以 CMake 里新增依赖目录时，只要顺手重新 configure 一次，本脚本会自动跟随；
内置列表只是兜底。

## 常见失败的处理

| 报错 | 含义 | 改法 |
| --- | --- | --- |
| `C2061: syntax error: identifier 'Xxx'` | 头文件用了 `Xxx` 但没 include 定义它的头 | 在该头文件顶部补 `#include`，不要在 `.cpp` 里补 |
| `C7568: argument list missing after ...` | 同上是模板类型（`List`、`Shared`）未声明 | 同上 |
| `C3861: 'xxx': identifier not found` | 平台 API 靠别的文件传染（如 `timeBeginPeriod`） | 在使用处显式 include `<mmsystem.h>` 等 |

## 为什么要单独成脚本

unity 构建下"能编过"不等于"依赖是显式的"。这类问题平时不会被发现，一旦要拆 TU、
要在别处复用某个 `.cpp`、或者只是调整 `xx.cpp` 里的 include 顺序，就会集中爆发。
把这条检查放进日常构建或 CI，成本约 1 分钟，可以长期锁住这个约束。

TU 覆盖那一半是为了另一件事：`XX_UNITY_BUILD=OFF` 的构建依赖六份手写的成员清单，
新增一个 `xx_foo.cpp` 却忘了写进 `tu_*.cpp`，编译不会报错，只会在链接或运行时缺符号。
脚本把这份清单和磁盘内容对账，缺失、重复、多余都会点名。

## 与 TU 拆分的关系

分组边界与实测数据见 `docs/tu-split-plan.md`。当前状态：

| 配置 | 来源 | 说明 |
| --- | --- | --- |
| `XX_UNITY_BUILD=ON`（默认） | `src/xx.cpp` | 单编译单元，`xx.lib` 15.4 MB |
| `XX_UNITY_BUILD=OFF` | `src/tu_core/platform/render/audio/ui/framework.cpp` | 六单元，编译更并行、错误更局部，`xx.lib` 47.4 MB |

两种配置产出的 `examples_window.exe` 均为 3.71 MB，`--ui-input-smoke` 均 462 checks / 0 failures。