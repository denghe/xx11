# meshing 迁移可行性报告

调研日期：2026-12-09。源项目：`C:\Codes\meshing`；目标项目：`C:\Codes\xx11`。

文中 `.cs` 文件位置相对源目录，其余仓库路径相对目标目录；验证产物均在目标的 `build/` 下。

实施进展（2026-12-09）：本文保留调研时的结论。原生演示现已实现，
Debug/Release 构建、CPU 对照测试和 GPU 读回检查通过；实际窗口已验证丘陵、
塔柱增删、线框、缩放及菜单重新进入。构建、操作及实现范围见
[examples/meshing/README.md](../examples/meshing/README.md)。
后续已接入 enkiTS 后台构网、结果版本验收及退出清理，实施细节和验证进展见第 4.4 节。

## 1. 结论与建议

**迁移可行，建议将算法移植为原生 C++，首先落地到已有的 `examples/meshing`。** 当前框架足以承载演示需要的窗口、输入、UI 和 D3D11 绘制；主要工作是移植纯 CPU 网格生成、修正已发现的正确性问题，以及补齐专用的 3D 渲染过程。

这不是直接复制源码的迁移：源端为 C# / .NET 7 / Silk.NET / OpenGL 3.3，目标端为 C++23 / Win32 / Direct3D 11。体素数据和 greedy meshing 思路可复用，窗口、输入、GPU 缓冲和着色器需要按目标框架重写或接入。

建议首期保留 `32³` chunk、byte 材料编号、不透明体素、非索引三角形和同步构网，恢复原演示的丘陵、飞行相机及线框显示。**静态演示迁移的复杂度为中等；支持可靠动态编辑的复杂度更高；无限世界、透明体素、完整地形引擎属于另外的功能建设。**

| 路线 | 适配成本与结果 | 建议 |
| --- | --- | --- |
| 原生 C++ 移植 CPU 算法，使用 D3D11 绘制 | 需要一次语言和渲染接口转换；可直接复用当前工程工具链 | 采用 |
| 嵌入 .NET 或增加 C# 桥接 | 仍须处理图形上下文、跨语言数据和运行时部署；对约 69 KB 的源码收益有限 | 不作为首选 |
| 独立运行原 C# 程序 | 可用于视觉参照，不能完成当前示例内的集成 | 仅作辅助 |

## 2. 调研基线及已验证结果

| 项目 | 基线 |
| --- | --- |
| 源版本 | `2c26c1bb5afa3fcb24ec72cca3d6cdb806f192a9`，最近提交日期 2024-03-30，调研开始时工作区干净 |
| 目标版本 | `715d0b284f91671423e8ae4d83bc800e1a6dcc07`，提交说明 `create new project: examples/meshing`，调研开始时工作区干净 |
| 源代码规模 | 26 个 `.cs` 文件，合计 69,240 bytes；核心 `ChunkMeshActual.cs` 784 行 |
| 本机工具链 | CMake 4.2.3、Visual Studio 18 2026、MSVC 19.52、Windows SDK 10.0.26100.0；另有 .NET SDK 11.0.100 |
| 依赖 | 目标仓库所列 Git 子模块均已初始化；本次目标构建未增加依赖 |

### 2.1 目标入口已实际编译通过

在目标根目录执行：

```powershell
cmake -S examples/meshing -B build/meshing-feasibility -G "Visual Studio 18 2026" -A x64
cmake --build build/meshing-feasibility --config Debug --target examples_meshing --parallel 4
```

两步均成功，产物为 `build/meshing-feasibility/Debug/examples_meshing.exe`。第三方库存在编译警告，未阻断构建。该结果确认当前示例及依赖的构建基线可用，**尚不代表体素功能或 GPU 画面已验证**；本次未启动图形窗口，未做帧率测试。

根目录构建的是 `xx` 库；迁移演示应以 `examples/meshing` 作为 CMake 源入口。

### 2.2 原算法边界问题已通过 CPU 实验复现

在隔离的 .NET 11 临时项目中原样复制 16 个算法源文件，替换全局断言、顶点/上传接口为最小替身，不调用 OpenGL，也未修改源仓库。

构造两个沿 X 相邻的 chunk：A 的局部 `(0,0,0)`、`(0,0,1)` 实心，XN 邻居的对应第一格为空、第二格实心。A 的 X- 面应只覆盖一个单位格；实际生成的矩形覆盖 `z=0..2`，面积为 2。

```text
XN quad: p0=<0, 0, 0>, p1=<0, 0, 2>, p2=<0, 1, 0>
Expected XN surface area=1; actual=2; quads=1; vertexCount=36
```

`vertexCount` 为该 chunk 所有朝向的总顶点数。实验工程及输出位于 `build/meshing-feasibility-algorithm/`，日志为 `run.log`。复现命令：

```powershell
dotnet run --project build/meshing-feasibility-algorithm/algorithm-harness.csproj -c Release --no-restore
```

该实验验证的是原 CPU 合并逻辑的问题，未验证 Silk.NET 或原图形程序。

### 2.3 原 C# 项目已完整编译，实屏运行受本机运行时限制

26 个源文件与原 `meshing.csproj` 原样复制到 `build/meshing-feasibility-source/` 后，使用现有 .NET SDK 11 构建 Release 成功，0 个错误；首次 NuGet 恢复约 2 分钟，只有指向 .NET 7 已停止支持的 `NETSDK1138` 警告。完整输出保存在该目录的 `build.log`。恢复完成后的复核命令：

```powershell
dotnet build build/meshing-feasibility-source/meshing.csproj -c Release --no-restore --nologo -v minimal -p:NuGetAudit=false
```

原程序启动时因本机缺少 `Microsoft.NETCore.App 7.0.0` 退出，尚未进入图形初始化；因此未确认原演示的 OpenGL 实屏效果。此环境限制不影响原生 C++ 迁移路线，也不构成源代码编译失败的证据。

## 3. 源功能与目标能力对照

### 3.1 源项目真正提供的能力

| 内容 | 实际行为与依据 |
| --- | --- |
| 体素数据 | 单个 `byte index`；0 为空，非零为实心材料。`Voxel.cs:7`、`ChunkMeshActual.cs:663` |
| Chunk 布局 | 固定 32×32×32，索引为 `y + x*32 + z*1024`，Y 连续。`Constants.cs:5`、`Chunk.cs:83` |
| 地图结构 | 固定步长的 32³ chunk 槽位，体素数组按需分配；设计上每轴最多 32 chunks，即 1024 voxels。`Map.cs:7`、`:41` |
| 遍历加速 | 每个 XZ 列记录 min/max 高度；空列 min=32、max=0。`Chunk.cs:31`、`ChunkMeshActual.cs:29` |
| 贪心合并 | 六个朝向分别记录访问状态，先形成条带，再扩展矩形；仅合并相同材料。`ChunkMeshActual.cs:111` |
| 可见面 | 相邻体素为空才输出面；两个不同的非零材料之间仍不输出内部面。`ChunkMeshActual.cs:663` |
| 网格输出 | 每矩形 2 个三角形、6 个非索引顶点；顶点为 position float3、normal float3、bary float2、textureID int，共 36 bytes。`VoxelVertex.cs:13` |
| 显示方式 | 按朝向设置亮度，程序化网格和重心坐标线框；声明了材料 ID，但 shader 未实际用于纹理采样。`VoxelShader.cs:48`、`:68` |
| 地图边界 | 六邻居采样；地图外通过空/满虚拟 chunk 控制外壳；另有强制输出 chunk 边界面的选项。`ChunkMesh.cs:38`、`ChunkMeshActual.cs:676` |
| 执行方式 | 在 Render 内同步构网，然后立即创建并上传 GL buffer；没有实际后台构网调度。`MapRenderer.cs:96`、`ChunkMeshSetup.cs:14` |
| 演示场景 | 64³ 地图、正弦丘陵、飞行相机、Space 线框。地形高度低于一个 chunk，不能充分覆盖垂直跨 chunk 等情况。`MapRenderer.cs:11`、`Client.cs:82` |

源项目未提供完整的纹理材料系统、透明排序、AO、LOD、流式无限世界、存档、碰撞或编辑工具。README 提到的完整 Vercidium 引擎不在本仓库的迁移范围内。

### 3.2 目标能力及缺口

| 能力 | 已有内容 | 需要处理的部分 |
| --- | --- | --- |
| 独立示例 | `examples_meshing`、C++23、场景和 UI 生命周期 | 当前仅标题与 Esc 提示，需要体素场景。`examples/meshing/src/scene_menu.cpp:5` |
| 窗口与输入 | Win32 窗口、键鼠、窗口大小变化、退出清理 | 新增飞行相机控制，并按 `delta` 计算移动量。`include/xx_gamebase.h:86` |
| GPU 管线 | `DX11Pipeline` 支持自定义 input layout、HLSL、常量和非索引 Draw | GLSL 重写为 HLSL；按 36-byte 顶点定义布局。`include/xx_dx11.h:112` |
| GPU 网格存储 | COM 资源、动态顶点上传能力 | 每个 chunk 的持久顶点缓冲和空网格处理；共享管线不能代替全部 chunk 的存储。`include/xx_dx11.h:95` |
| 深度 | FBX 示例已有深度纹理、状态、3D 绘制范例 | 普通目标绑定的 DSV 为 nullptr，须新增体素 pass 的深度附件和清理。`src/xx_dx11.cpp:629` |
| 相机与数学 | FBX 示例已有右手系 LookAt、透视和矩阵计算 | 通用 `xx::Camera` 仅支持二维；另建示例局部 3D 相机。`include/xx_camera.h:6` |
| 并行 | 已链接 enkiTS，Box2D 适配中有用例 | 尚无体素任务队列、快照或结果版本管理；`xx::Task` 是协程。`include/xx_box2d.h:62`、`include/xx_task.h:24` |
| 测试 | 现有 gamepad/window 独立测试脚本 | 建立纯 CPU 体素测试入口；根 CMake 强制关闭 `BUILD_TESTING`，不能默认认为 CTest 会发现测试。`CMakeLists.txt:3` |

`GLInit`、`GLTexture` 等名称在当前框架中仍存在，但实际持有 D3D11 资源，不是可直接接收原 OpenGL 代码的后端。依据：根 `CMakeLists.txt:48`、`include/xx_gl.h:35`。

## 4. 主要风险与处理办法

### 4.1 正确性和资源管理

| 优先级 | 问题及证据 | 迁移时的处理 |
| --- | --- | --- |
| 必修 | 跨 chunk 扩展矩形时，第二轴的邻居采样坐标没有更新；X± 使用固定 `netZAccess`，Z± 使用固定 `netXAccess`，Y± 仍传初始 `zAccess`。`ChunkMeshActual.cs:151`、`:243`、`:333`、`:425`、`:532`、`:623` | 按当前候选体素的坐标采样邻居；补六朝向的非均匀遮挡案例。X- 最小反例已实测产生额外遮挡面，其余同类路径为源码检查结论 |
| 编辑前必修 | 边界修改只让自身 dirty，邻 chunk 旧网格不会重建。`Map.cs:46`、`Chunk.cs:61` | 修改面边界时标记对应邻居；chunk 新建/卸载同样传播 |
| 必修 | 二次构网断言旧 buffer 必须为空；新结果为空时不会清除旧 buffer；缺少 VBO/VAO、Chunk/Map 的完整释放路径。`ChunkMeshSetup.cs:9`、`:19`、`VertexBuffer.cs` | RAII 管理 CPU/GPU 资源；成功后替换旧 mesh，空结果将 vertexCount 置零并清理旧显示；异常时保留 dirty |
| 应修 | 删除体素后扫描只移动指针，写回高度仍用旧 `access`。`ChunkHeightmap.cs:49`、`:81` | 修正 min/max 扫描并覆盖删除最低、最高和最后一格；现有问题通常扩大扫描范围，不据此声称必然漏面 |
| 必修 | 地图尺寸只用 Debug.Assert 检查32整除，没有完整限制正数和每轴≤32。`Map.cs:12`、`:41` | 保留固定槽位时增加运行时检查和边界契约；改变地图布局后同步修改步长和索引，不能只改 ChunkSize 常量 |

`ChunkMeshComparison.cs` 包含旧的四参数辅助重载，`ChunkMeshActual.cs:672` 起另有实际调用的五参数重载。二者并存不是签名编译错误；迁移时只保留明确使用的实现。

### 4.2 临时内存不能原样照搬

以下是源码静态计算，不是进程内存实测：

| 数据 | 单份容量 |
| --- | ---: |
| Chunk 体素 | 32 KiB |
| min/max 高度图 | 2 KiB |
| 六向 `int[32768]` 访问表 | 768 KiB |
| 固定临时顶点数组 `32768×6×6×36` | 40.5 MiB |
| 单份构网工作区合计 | 41.25 MiB |

依据：`TempMeshData.cs:5`、`:14`，`MeshVisiter.cs:5`、`:17`。固定顶点数组是宽松容量上界，不是一般场景实际生成量。两个池的缓存阈值是 32，按需分配；若未来并行时各积累 32 份，可缓存约 **1.29 GiB** 工作区，且 Count 检查并非严格并发上限。

建议顶点数组按实际输出增长、按工作线程复用工作区，并设缓存预算。首版仅使用一份同步工作区；记录输出顶点数、容量和峰值后，再决定访问表及顶点压缩。原算法是否比其它算法更快，必须在目标工具链和数据集上实测，不能由源码规模推断。

### 4.3 D3D11 接入的具体风险

1. **坐标、矩阵和绕序。** 源端为 OpenGL，目标按现有 FBX 示例的右手系、D3D 0～1 深度及 `row_major` / `mul(vector, matrix)` 约定实现。单独验证六面法线、背面剔除和近远裁剪，避免直接复制矩阵上传方式。参考 `examples/window/src/fbx_gpu_frame_baker.cpp:158`、`:429`、`:440`。
2. **深度和 UI 状态恢复。** 通用 `FrameBuffer::Begin/End` 不会自动提供3D深度。开始 3D pass 前结束2D批处理，显式绑定颜色/深度、viewport、深度、剔除和混合状态；结束后恢复，并解除同一纹理的输入/输出冲突。参考该 FBX 示例 `:126`、`:1314`、`:1368`。
3. **每个 chunk 的 GPU 数据。** `DX11Pipeline` 仅有一个 `vertexBuffer`。建议 shader/input layout 共享，每个 `GpuChunkMesh` 独立持有缓冲和 vertexCount，绘制时绑定对应缓冲；仅在 dirty 重建后上传。直接对同一管线依次 Upload、以后只 Draw，无法保留各 chunk 的独立数据。
4. **索引宽度。** 当前 `UpdateIndices` 及通用绑定固定 `uint16_t/R16_UINT`；首版非索引输出不受该限制。后续改索引网格时须处理 65535 顶点限制，使用分批或新增32位索引支持。依据 `src/xx_dx11.cpp:779`、`:820`。
5. **平台边界。** 本方案以 Windows/D3D11 为目标；当前头文件直接包含 D3D11/WRL。CPU 模块可以保持可移植，但 macOS/Linux 显示支持需要另行评估图形后端，不能从现有 CMake 的 APPLE 分支推定已支持。
6. **离屏色彩和透明度。** 当前普通离屏纹理为 `R8G8B8A8_UNORM`，最终 HDR 合成器将场景数值视为 sRGB 编码再解码。复刻棋盘亮度时可保持显示编码数值；若增加线性光照，应在写入该纹理前编码为 sRGB，避免重复解码导致偏暗。不透明地形应输出 `alpha=1`，不能照搬源端 `vec4(vBrightness * grid)` 中同时变小的 alpha。此方案用于 SDR 内容的现有输出路径，不保留真正 HDR 高光。依据 `src/xx_gl.cpp:303`、`src/xx_dx11.cpp:424`、FBX 示例 `:350`。

### 4.4 后台构网实施进展

源端使用线程安全缓存容器，不代表体素、dirty 和 GPU 操作已经线程安全。目标 `xx::Shared/Weak` 的引用计数也明确非原子（`include/xx_ptr.h:47`）。

2026-12-09 后续实施已接入 `voxel_mesh_tasks`：渲染线程捕获中心 chunk 与六个邻接面，
每份约 40 KiB，后台任务独占快照和输出，不访问实时地图或 `xx::Shared/Weak`。
结果包含唯一世界 ID、chunk 槽位、位置和修订号；渲染线程验收后才创建或替换 GPU 缓冲。
自身编辑、边界邻居变化、新建 chunk 和构网选项变化均递增受影响 chunk 的修订号，
无变化的写入不递增；编辑期间到达的旧版本、已取消任务和旧世界结果均被丢弃。

工作线程数默认为硬件线程数减一，限制在 1～4。任务使用仅绑定工作线程的 enkiTS
`IPinnedTask`，避免普通任务队列满时在提交线程内联执行构网；任务和未领取结果共用
与工作线程数相同的槽位，限制同时存在的快照和结果数量。输出容器按工作线程复用，
每线程最多缓存 2 MiB 容量，空闲缓存总量最多 8 MiB；超限输出领取后释放。
等待期间保留旧 GPU 网格，
当前版本的空结果清除旧显示，构网或上传失败保留 dirty 并重试。D3D11 上传和资源操作
始终留在渲染线程。退出时先取消、排空并等待线程结束，再释放任务与 GPU 资源；
已运行的单个 chunk 构网正常完成，未运行的取消任务跳过。

UI 的 `Pending` 表示尚未上传当前版本的 chunk 数。`Mesh` 是本次领取的后台任务
执行耗时总和，可包含过期结果；`Upload` 为渲染线程上传耗时。并行任务耗时之和
不能作为单帧停顿或端到端延迟。CPU 对照与实际 enkiTS 异步测试已通过 Debug/Release，
覆盖快照独立性、容量限制、六面及选项变更后的失效、同地址世界替换、世界移动、
异常重试和带任务退出；实时地图及快照输出均与独立单位面参照核对。异步 GPU 读回
检查已通过 Debug/Release，并覆盖首帧延后生成、等待期间保留旧显示、丢弃编辑过期
结果、静态缓冲复用、带任务切换世界和反复退出渲染器。

## 5. 推荐落地方式

### 5.1 模块边界

首先在 `examples/meshing/src/` 内形成以下边界，成熟后再提取到 `xx` 公共库：

| 建议文件/模块 | 职责 | 源端参考 |
| --- | --- | --- |
| `voxel_chunk.h/.cpp` | byte体素、列高度图、索引、RAII | `Voxel`、`Chunk*` |
| `voxel_map.h/.cpp` | chunk管理、邻居采样、边界策略、dirty传播 | `Map*`、`ChunkMesh`邻居逻辑 |
| `voxel_mesher.h/.cpp` | 纯CPU greedy算法、工作区、顶点输出 | `ChunkMeshActual`、`MeshVisiter`、`TempMeshData` |
| `voxel_renderer.h/.cpp` | HLSL、共享管线、chunk顶点缓冲、离屏颜色/深度 | 重写 `VoxelShader`、`VertexBuffer` |
| `scene_meshing.h/.cpp` | 丘陵数据、3D相机、输入、线框、统计和UI | 替代 `Client`、`MapRenderer` |
| `tests/meshing/` | 无窗口CPU验证、基准入口 | 新增 |

纯 CPU 模块只依赖标准类型和容器，避免包含 `xx.h`、窗口或 D3D11。`VoxelVertex` 初期保持 36 bytes，通过 `sizeof` 和成员偏移检查约束布局；材料字段对应 `DXGI_FORMAT_R32_SINT`。

首选将3D内容画到带深度的颜色纹理，再使用现有2D合成与UI显示。这样可复用当前框架，不必先扩展全局 backbuffer 的深度生命周期。数学、深度目标、状态恢复可参考 FBX 示例的小段实现，整体引入 FBX baker 或 ufbx 没有必要。

```mermaid
flowchart LR
    A[世界数据/编辑] --> B[自身及相关邻居 dirty]
    B --> C[纯 CPU greedy mesher]
    C --> D[CPU mesh]
    D --> E[渲染线程更新 chunk GPU buffer]
    E --> F[颜色 + 深度的 3D pass]
    F --> G[现有 2D 合成与 UI]
```

示例 CMake 已对 `src/*.cpp` 使用 `CONFIGURE_DEPENDS`，新增示例文件可被发现。根库实际通过 `src/xx.cpp` 聚合 `.cpp`，以后提取到公共库时还须接入该编译入口，不能只把文件放进 `src`。

### 5.2 阶段、工作量与完成条件

以下为一名熟悉当前工程的 C++ 开发者的工程估算，不是性能实测或交付承诺；按 Windows、单线程、不透明体素、原演示规模计。

| 阶段 | 交付与验收 | 预计人日 |
| --- | --- | ---: |
| A：数据与CPU算法 | 移植数据/高度图/邻居采样/greedy，修复跨chunk合并，完成核心正确性对照 | 1～2 |
| B：3D显示 | HLSL、持久chunk缓冲、深度、飞行相机、线框和UI合成 | 1.5～2 |
| C：回归与测量 | 资源释放、窗口变化、典型数据集统计、文档与构建复核 | 1～2 |
| 合计 | 可演示、具备核心正确性验证的迁移版本 | 约4～6 |
| 增量：可靠编辑 | 边界dirty传播、反复增删、空结果/失败重建、生命周期测试 | 另1～2 |
| 增量：后台构网 | enkiTS、快照/版本、取消、上传队列与内存预算 | 另1～3 |

首期可以确定数据、接口和显示方案，不需要先建设全局3D引擎。索引化、压缩顶点、视锥裁剪和稀疏世界应按测量结果分别推进。

## 6. 验收标准

CPU 正确性应以简单逐体素逐面算法为参照，把 greedy 矩形展开为带方向和材料的单位面集合进行比较；避免只比较顶点数量或要求输出顺序一致。另检查矩形覆盖是否重复、是否越界。

| 类别 | 必测场景与判定 |
| --- | --- |
| 基本形体 | 空chunk输出0；单体素6矩形；无遮挡实心chunk为6矩形、12三角形、36顶点 |
| 材料 | 同材料可合并，不同材料不合并；相邻非零材料间按opaque契约隐藏内部面 |
| 接缝 | 六朝向的邻居为空/实心/未分配/非均匀遮挡；特别覆盖本次实测反例 |
| 边界策略 | 地图外空/满策略，以及强制输出chunk边界面的选项符合约定 |
| 高度图与编辑 | 删除列最底/最高/最后一格，边界增删后双方重建，实心变空不残留旧网格 |
| 生命周期 | 多次进入退出场景、反复重建、地图销毁、失败路径不持续累积CPU/GPU资源 |
| 渲染 | 六面法线与绕序、正确遮挡、飞行相机、线框、窗口缩放、灰阶亮度、UI叠加和SDR/HDR输出模式切换 |
| 性能 | 分开记录CPU构网、GPU上传和每帧绘制；数据集包含原丘陵、实心、棋盘和多材料，记录工作区峰值与GPU容量 |

当前已确认目标 Debug 和原 C# Release 构建可用，并复现了一个原算法问题；未完成上述迁移验收，也未测得迁移后的 FPS、构网耗时或内存峰值。

## 7. 许可证与交付建议

源代码为 MIT，版权为 `Copyright (c) 2024 Vercidium`，允许移植、修改和商业使用。目标主仓为 Unlicense；移入源端的实质代码时，应在对应文件保留来源/版权，并随仓库附上原 MIT 许可全文，例如 `third_party/licenses/vercidium-meshing-MIT.txt`。不要把移植部分的 MIT 声明替换成目标主仓声明。

建议实施顺序为 **CPU 正确性 → D3D11 显示 → 资源与测量 → 动态编辑 → 按需并行化**。下一步可直接按 A/B/C 阶段在 `examples/meshing` 开始实现；本次交付仅为调研报告及隔离的验证产物，未迁移业务代码。
