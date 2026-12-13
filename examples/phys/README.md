# Phys 场景示例

入口菜单位于 `src/scene_menu.cpp`，点击 `snake (GPU)` 打开 compute 场景，点击 `snake (CPU)` 打开纯 CPU 参考场景；也可以用 `--snake` 或 `--snake-cpu` 直接启动。菜单里的 `bugs (CPU)` / `bugs (GPU)` 是同一个虫子链场景的两种后端，分别用 `--bugs`、`--bugs-gpu` 启动。
`snake (CPU)` 是从 GPU 化之前（`14afa35^`）提取的独立场景，保留当时的 CPU 求解与 Quad 绘制代码。两个场景右上角都有显眼的 `GPU` / `CPU` 标题和一行说明，便于并排对比。
默认显示 8 条横向舒展的八字赛道，每条赛道各有一条蛇，起点错开。赛道错位重叠并密集排列，数量增加时自动换行，使整组布局保持紧凑，避免一直向单一方向拉长。蛇头沿各自赛道匀速移动，身体和蛇尾通过受角度限制的挂接点跟随；赛道和蛇之间允许交叉穿过。

在仓库根目录构建（Windows、MSVC C++23、CMake 4.0+）：

```powershell
cmake -S examples/phys -B build/phys -G "Visual Studio 18 2026" -A x64
cmake --build build/phys --config Release --target examples_phys --parallel 4
& .\build\phys\Release\examples_phys.exe --snake
# 指定初始赛道数量，也会直接进入蛇场景
& .\build\phys\Release\examples_phys.exe --tracks 24
```

也可以通过仓库根 CMake 项目或 CLion 构建、运行 `examples_phys` 目标。
构建后会将 `res/` 复制到程序旁边，可从任意工作目录启动。

左侧面板可选择 1～16384 条赛道，每条赛道对应一条蛇。数量滑块采用对数刻度，便于调整较小的数量。若需指定精确数量，可用 `--tracks N`。赛道数和身体节数在拖动时预览数值，松手后应用一次。速度和缩放在拖动时实时生效。改变赛道数量时自动排列并适配视图，也可点击 `Fit view` 重新对准全部赛道和蛇。

速度（0～600 像素/秒，0 暂停）、蛇的缩放（0.15～1.50）、身体节数（0～100，初始 5 节）和角度上下限统一应用于所有蛇。身体节数不包含头、尾，0 节时头直接连接尾。
角度输入接受 0～360 的数字，且下限不能超过上限；无效输入会提示，继续使用上一次有效值。`Restart` 保留赛道数量和运动配置，让所有蛇从各自的初始位置重新开始运动。

在右侧场景内按住鼠标右键拖拽可平移视图，松开后按最近 0.3 秒的拖动速度惯性滑动并逐渐停止，重新按下右键可停住。滚轮以光标所在位置为中心缩放视图，通常为 0.05～4 倍。如果上次适配整个场景需要更小的缩放，滚轮下限随之降低。惯性采样、限速和衰减参数沿用 `ScrollView`。左侧控件保持固定，失焦或调整窗口大小时停止拖拽和惯性。

图片统一朝正右，局部 +X 为 0°，后方为 180°。每个子节的红点与父节的蓝点重合，父节限制蓝点到子节的朝向。默认 150°～210° 对应相邻图片朝向差 -30°～30°；蛇头和每节身体都应用同样的限制。运动模型在 `src/snake_motion.h`，使用沿路径驱动的几何约束求解；没有重力或碰撞，交叉处允许穿过。

所有赛道共用一份局部 `MovePathCache`（采样步长 0.25 像素），每条蛇独立保存 double 圈内距离。移动时通过相邻位置和方向插值保持低速平滑，正常更新用比较和减法绕圈；赛道绘制共用预计算的 240 段轮廓，每帧只做平移和缩放。

三张透明 PNG 位于 `res/snake_head.png`、`res/snake_body.png`、`res/snake_tail.png`，尺寸都是 192×128。蓝点图片坐标为 (40,64)，红点为 (152,64)，中心点间距为 112 像素。头只有蓝点，身体有蓝/红点，尾只有红点。标记由场景叠加，可通过 `Show attachments` 开关显示；蓝色圆环与红色中心点重合表示连接，蛇头的蓝色弧线表示限制范围。
可运行 `powershell -File examples/phys/tools/generate_snake_assets.ps1` 重新生成图片。

`Esc` 从场景返回菜单、从菜单退出，`Ctrl+Shift+Tab` 打开/关闭控制台，`Alt+Enter` 切换窗口/无边框模式。
支持 `--snake`、`--snake-cpu`、`--tracks N`（1～16384 的整数，默认 8）、`--snake-smoke`、`--bugs`、`--bugs-gpu`、`--bugs-chains N`（0～160000，两个 bugs 场景通用）、`--bugs-gpu-smoke`、`--auto`、`--sdr`、`--hdr`、`--vsync`、`--seconds N` 和 `--help`。`--tracks N` 会直接打开蛇场景。`--snake-cpu` 直接打开纯 CPU 参考场景（优先于 `--snake`），并同样接受 `--bodies`、`--speed`、`--snake-scale`、`--markers` 和 `--tracks`。

EXE 自动测试使用独立且不可见的 Win32 桌面，避免弹窗、抢焦点或影响当前桌面的输入。启动器不切换桌面，输出写入日志，超时会终止本次启动的测试进程：

启动器通过子进程环境变量 `XX11_SILENT_DESKTOP` 指定预期桌面；`examples_phys` 在创建任何窗口前核对自身桌面，不匹配则退出。程序日志首行的 `Silent desktop verified before window creation` 记录实际 PID、线程和桌面名称；启动器也尝试枚举独立桌面和当前输入桌面的目标窗口，以提供额外的外部校验。

```powershell
# 在隔离桌面验证实际控件的配置回调，然后自动退出
python tests/phys/run_silent.py --timeout 120 -- --snake-smoke --sdr
# 静默运行真实渲染循环 3 秒
python tests/phys/run_silent.py --log build/phys/render.log -- --snake --sdr --seconds 3
# 静默验证较多赛道的真实渲染循环
python tests/phys/run_silent.py --log build/phys/tracks-render.log -- --tracks 1000 --sdr --seconds 3
# 大容量固定步长测试，等待预热完成再测量
python tests/phys/run_silent.py --log build/phys/tracks-max.log --timeout 120 -- --tracks 16384 --bodies 100 --speed 600 --snake-scale .15 --markers off --sdr --snake-benchmark 180
```

`--snake-smoke` 通过进程内的控件调用和输入状态验证赛道数量、视图适配、所有蛇共用的速度/缩放/节数/角度配置，以及右键拖拽、惯性和失焦取消行为，无需桌面鼠标或键盘；启动器默认日志为 `build/phys/silent.log`。

默认使用 D3D11 compute shader 求解身体。CPU 为每条蛇保留 `double` 圈内距离和一个蛇头，并上传各运动子步的局部蛇头姿态。GPU 按子步及头到尾顺序求解，绘制时复用最近一次计算的描述缓冲。姿态按节存储，容量从 64 起按需翻倍。扩容在 GPU 上按行复制已有姿态，减少条数时复用容量。计算、绘制和边界归约使用同一实际行跨度。需要 feature level 11.0，初始化失败时记录原因并使用 CPU，基准及 GPU 测试则报告失败。`--snake-backend cpu` 可选择 CPU 求解和绘制路径。

初始化、Restart、增加赛道和修改节数时，GPU 场景将预热拆到多帧，每次 Dispatch 最多推进 32 步。`Preparing` 期间显示赛道和已经就绪的蛇。增加赛道时原有蛇继续运动，新蛇预热完成后显示。重启和节数变化会重建全部蛇。大场景的预热可能持续数百帧，开启垂直同步会延长等待时间。基准在计时前完成所有预热。

正常运动和绘制不读回姿态。`Fit view` 和自动适配先按赛道预览，预热完成后由 `src/snake_gpu_bounds.cpp` 在 GPU 上归约所有实际蛇节的包围盒，再同步读回 16 字节。预热期间手动平移或缩放会取消后续的自动适配。完整姿态只在测试时读回。

可用 `--bodies 0..100`、`--speed 0..600`、`--snake-scale 0.15..1.5` 和 `--markers on|off` 指定初始配置。GPU 的约束、长期绕圈、1000×100 压力、离屏绘制和真实场景控件回调测试，以及固定 60 Hz 的 CPU/GPU 性能对比，都通过不可见桌面执行：

```powershell
python tests/phys/run_silent.py --log build/phys/compute-smoke.log --timeout 120 -- --snake-gpu-smoke --sdr
python tests/phys/benchmark_compute.py --frames 180 --repetitions 3
# 只比较 1000 条、100 节、速度 600、缩放 0.15；分别关闭和打开挂接标记
python tests/phys/benchmark_compute.py --stress-only --frames 180 --repetitions 3
```

基准排除初始化及 60 帧预热，采用相同相机和 `dt=1/60`，交替顺序运行 CPU/GPU，每次仅运行一个进程。CPU 准备/提交、GPU compute、GPU 绘制区间和整帧耗时分别记录；GPU 时间戳延后查询，只有结束时排空查询。完整 JSON、Markdown、逐次日志及隔离日志默认保存到 `build/phys/compute-benchmark/`；实测说明见 [COMPUTE_PERFORMANCE.md](../../tests/phys/COMPUTE_PERFORMANCE.md)。

独立运动测试（无需图形设备）覆盖多赛道布局和数量边界、每条赛道的独立运动、挂接重合、角度限制、0/5/100 节身体、缩放、暂停与匀速运动，也通过静默启动器运行：

```powershell
cmake -S tests/phys -B build/phys-tests
cmake --build build/phys-tests --config Release
python tests/phys/run_silent.py --exe build/phys-tests/Release/snake_motion_smoke.exe --log build/phys-tests/motion.log --timeout 60 -- motion-test
```

## bugs 场景

`bugs` 场景移植自旧的 `xx_examples/_1_bugs`（2024 年的 xx2d API），入口是菜单里的 `bugs` 按钮或 `--bugs`；代码在 `src/scene_bugs.h` / `src/scene_bugs.cpp`。

- 空间网格：旧的 `xx::SpaceGrid<BugBody>` 对应 `xx::Grid2dCircle<BugBody*>`，节点索引保存在 `BugBody::nodeIndex`；对象由 `std::vector<xx::Shared<BugBody>>` 持有，删除时 swap-remove 并维护 `BugBody::index`。
- 链：头随机选目标并以受限角速度（`xx::AngleStep`，最小角 `2π/32`）前进；身体节以固定 10 像素距离跟随 `prev`；`prev` 是 `xx::Weak`，被切断后剩余部分自动成为新的头，与原例的 `SpaceGridWeak` 行为一致。
- 按钮：`clear`、`+1`、`+100`、`+1000` 创建链（场景启动时为空，长度 10～200 随机），`Menu` 返回菜单。
- 键盘鼠标：鼠标滚轮或 `Z` / `X` 缩放（0.1～5 倍，滚轮以光标所在位置为中心，每格 ×1.15），`A` / `D` 调整命中半径（20～500），右键拖拽平移地图，左键点击切断命中范围内的身体节。
- 坐标：场景自带 logic ↔ screen 变换，没有使用 `xx::Camera`（当前 `Camera::ToGLPos` 会 FlipY，而 Quad/Line 着色器是 y-up）。
- 固定步长：引擎没有 `cDelta` / `cMaxDelta`，`bugs::Cfg` 自带 `1/60` 与 `0.1`，用累加器驱动 `FixedUpdate`。
- 图片：`res/bug_head1.png`（28×32）、`res/bug_body.png`（34×32）、`res/bug_tail.png`（32×32）。

```powershell
python tests/phys/run_silent.py --log build/phys/bugs-scene.log --timeout 60 -- --bugs --sdr --seconds 3
```

### bugs (GPU)

`bugs (GPU)` 把同一个虫子链模型搬到 compute shader：`src/bugs_gpu.h` / `src/bugs_gpu.cpp` 是求解器，`src/scene_bugs_gpu.h` / `.cpp` 是场景，CPU 版保持原样，两者共用 `bugs::Cfg` 与 `BugBody` 的调参值（用 `static_assert` 锁住）。

- 每个线程负责一条链，每组 64 个线程。超过 4,194,240 条链时，求解器按 D3D11 每维 65,535 组的上限计算最少行数，再把线程组均分到各行。每个非空模拟步只调用一次 `Dispatch`。着色器按 `id.x + id.y * rowStride` 取链段索引，`rowStride` 是每行的线程数，末尾多出的线程直接返回。
- 链头按 `xx::AngleStep` 的等价逻辑转向并前进 5 像素，后续各节依次跟随前一节，保持 10 像素间距。链内计算无需全局同步，也不需要每帧读回。
- 目标选择：`BugBody::GenRndPos` 的均匀圆盘分布在着色器里用按 `(slot, tick)` 散列的伪随机数实现，出界回落到地图中心；同种子同步数完全可复现。
- 存储：每节 32 字节（位置、朝向、`hasTarget`、目标点），最多 10485760 节（约 320 MB 状态）；链段缓冲从 163840 条起步，切断产生更多链段时会自动翻倍扩容。链用「连续槽位 + 起止」表示，切断只是把一个区间拆成两个，位置不需要搬运。切断留下的死槽位不原地复用，所以写满时 `+N` 会先把存活链压缩到状态缓冲前段（分块回读、只回传存活节）再重试，槽位预算随存活数量回落；只有压缩后仍放不下才停止创建，计数标签显示 `N / 10485760 (capacity reached)`，控制台同时输出一次提示。失去前驱的身体 `hasTarget` 仍为 0，因此下一帧自动成为新的链头，与 CPU 版 `prev` 弱引用过期后的行为一致。
- 整场景一次实例化绘制。顶点着色器直接读状态缓冲，按槽位类型（头/身/尾）从图集取矩形。一个实例的六个顶点都按旋转后的精灵中心和轴对齐包围盒判断可见性，计算中心时计入锚点偏移。死槽位和包围盒完全在视口外的实例输出退化三角形。跨越视口边缘的精灵保留全部顶点的 UV，由硬件裁剪三角形。
- 命中：点击那一帧的求解 dispatch 顺带把落在圆内的槽位用 `InterlockedAdd` 追加到命中表，CPU 只读回这一小段（最多 100000 个）再拆分链区间；不点击时不产生任何读回。

`--bugs-chains N` 让两种后端以相同工作量启动，便于对比（`--bugs-chains 200` 约 2.1 万节）：

```powershell
python tests/phys/run_silent.py --log build/phys/bugs-gpu-run.log --timeout 120 -- --bugs-gpu --bugs-chains 200 --sdr --seconds 4
python tests/phys/run_silent.py --log build/phys/bugs-cpu-run.log --timeout 120 -- --bugs --bugs-chains 200 --sdr --seconds 4
```

`--bugs-zoom Z` 指定两个 bugs 场景的初始缩放（0.05–4），用来对比不同 sprite 屏幕面积下的填充开销：

```powershell
python tests/phys/run_silent.py --log build/phys/bugs-zoom.log --timeout 120 -- --bugs-gpu --bugs-chains 30000 --bugs-zoom 0.2 --sdr --seconds 4
```

此前在同一负载（30000 链、318 万节）、关闭 vsync、SDR 下实测，缩放 0.2 约 435–480 fps，1.0 约 95–105 fps，2 约 50 fps，4 约 30 fps。每帧提交的顶点数相同（约 1920 万），帧率随精灵的屏幕填充面积增加而下降。视口剔除仍会运行顶点着色器。早期记录的「裁剪后 1.6–2.5 倍」来自当时错误的裁剪常量把画面切掉。

`--bugs-noblend` 用 alpha test 取代混合（`clip(color.a - 0.5)` 加 `GL_ONE/GL_ZERO`）。实测与混合持平：30000 链缩放 1 是 83/105/96 → 81/104/95，100000 链是 20/29/26 → 21/29/26。瓶颈是着色和写像素的数量，而不是混合单元的读改写，所以关掉混合并不省时间。

### 深度剔除（默认开启）

GPU bugs 场景默认就用深度剔除（`Game::GLInit` 里的 `bugsDepth = true`，`--bugs-depth` 保留为显式写法），并且左上角的 `depth cull` 复选框可以在运行时切换，切换后下一帧立即生效：精灵按槽位顺序写深度（`z = (slot + 1) / (count + 1)`，`LESS` 加写深度），输出合并阶段直接丢掉被更早精灵覆盖的像素，同一像素只着色一次。要和普通混合对照时，把 `GLInit` 里那行去掉即可。

```powershell
python tests/phys/run_silent.py --log build/phys/bugs-depth.log --timeout 300 -- --bugs-gpu --bugs-chains 100000 --bugs-zoom 1 --bugs-depth --sdr --seconds 8
```

深度支持随引擎一起编译，没有任何宏开关，全部对象都是懒创建：第一次调用 `DX11DepthTestBegin` 才按当前渲染目标尺寸建立 `D32_FLOAT`（不支持时回退 `D24_UNORM_S8_UINT`）深度缓冲和 `LESS` 深度状态，`DX11DepthTestEnd` 负责解绑并恢复无深度状态。没有场景调用它时，一帧里不分配、不绑定、不清除，实测 snake 基准的 GPU draw 时间与不带深度支持时一致（0.0144 ms）。设备不支持任何深度格式时 `xx::DX11DepthTestSupported()` 返回 false，场景只打印一行提示并按普通混合绘制。深度模式下像素着色器会补上 `clip(color.a - 0.5)`：否则透明纹素也会写入深度，把后面精灵的像素挡掉（早期实现在冒烟里只剩 162/546 个亮像素）。

实测（8 秒长运行的稳定段）：30000 链缩放 1 从 97 提到 350 fps，100000 链缩放 1 从 26 提到 93 fps，30000 链缩放 4 从 30 提到 155 fps。链上相邻 body 间距只有 2.4 像素而 sprite 是 5×5 像素，重叠严重，省下的确实是重复着色。代价是重叠处的颜色从「后画的在上」变成「先画的在上」：冒烟里覆盖像素集不变（546 与 546 相同），其中 736/2184 个通道值与混合不同。每个实例仍要走一次顶点着色，所以每帧 1920 万顶点的提交开销这一项并没有被消除。

同一台机器、SDR、关闭 vsync、200 条链（约 2.1 万节）实测：CPU 后端约 2600 fps，GPU 后端约 6700–7300 fps（约 2.6–2.8 倍帧率）。CPU 侧开销与节数成正比，GPU 侧每帧只提交一个 dispatch 和一个实例化绘制，节数越多差距越大。

`--bugs-gpu-smoke` 在不可见桌面校验链头限速与转角上限、相邻节间距、同种子重放和命中表。调度测试分别创建 4,194,240、4,194,241 和 10,485,760 条单节链，分块读回每条链，验证每条恰好前进一步。绘制测试把实例化路径和普通 Quad 的离屏结果逐像素比较，覆盖非居中锚点的旋转精灵部分露出视口的情况。支持深度格式的设备还会检查深度剔除后像素覆盖不变、重叠处颜色发生变化。

```powershell
python tests/phys/run_silent.py --log build/phys/bugs-gpu-smoke.log --timeout 90 -- --bugs-gpu-smoke --sdr
```
