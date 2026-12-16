# Pure GPU Snake Big

Follow the first apple from a key press to a pixel. The CPU owns the window,
collects input, measures time and submits commands. The GPU owns the board,
movement clock, turns, collisions, growth, food placement and scores. The
interactive loop never reads the board back.

The initial client area is 1280 × 800 and scales down on smaller desktops.
The board has 619 columns and 300 rows of 36-pixel squares. The outer frame
leaves 40 pixels on each side. The camera follows the snake head at a default
zoom of 16 screen pixels per cell; the mouse wheel zooms between the fit-to-board
view and 48 pixels per cell. Near a board edge the camera stops at that edge.
The footer has a speed slider from 0.2× to 100000× and a G-key auto mode.

## Build and play

Use Windows, CMake 4+, a C++23 compiler, a recent Windows SDK and DXC. The
program selects a hardware adapter with D3D feature level 12_0 or newer and
Shader Model 6.0 or newer.

From the repository root, build the lab independently with these commands.

```powershell
cmake -S labs/pure_gpu_snake_big -B build/pure-snake-big-check
cmake --build build/pure-snake-big-check --config Release --target labs_pure_gpu_snake_big
```

In CLion, open this directory directly or select `labs_pure_gpu_snake_big` in the
root project with `XX_BUILD_LABS=ON`. The lab has its own DX12 setup and
does not use the engine's `XX_DX_VERSION` setting or headers.

If DXC is missing from the search path, pass `-DSNAKE_DXC=C:/path/to/dxc.exe`
when configuring. [CMakeLists.txt](CMakeLists.txt) compiles HLSL 2021 to
`cs_6_0`, `vs_6_0` and `ps_6_0`. DXC writes byte arrays into generated
headers. The executable contains the shaders, font and artwork.

### Incremental build performance

On MSVC the build precompiles the stable Windows, D3D and WinRT headers in
`src/pch.h`. Project headers are deliberately excluded, so editing `gpu.h`,
`capture.h` or the shaders does not rebuild the PCH.

Measured with Ninja Release on an i7-14700K; wall time includes about 1.8 s of
`vcvars64.bat` and Ninja startup:

| Edit | Before PCH | After PCH |
| --- | ---: | ---: |
| Any `.cpp` | 3.4–7.1 s | 2.3–2.9 s |
| Any project `.h` | 4.1–7.1 s | 2.7–2.9 s |
| Any `.hlsl` / `.hlsli` | 3.5–4.3 s | 2.7–2.9 s |
| Clean build | 7.5 s | 8.5 s |

The clean build pays for the PCH once; the common edit loop is about 1–4 s
faster. For a clean-only or CI build, configure with `-DSNAKE_PCH=OFF`. For a
persistent command line, load `vcvars64.bat` once instead of reloading it for
every `ninja` invocation.

| Input | Effect |
| --- | --- |
| Space | Start, pause, resume or retry |
| Arrows or WASD | Start or queue up to two turns |
| Mouse wheel over the board | Zoom the camera around the snake head (fit-to-board up to 48 px per cell) |
| R | Reset to the ready screen and keep the session best |
| F | Toggle borderless fullscreen on the current monitor and restore the previous window |
| V | Toggle VSync (on by default). The footer shows the current setting. |
| H | Toggle HDR output for the game (on by default when available). The footer shows ON, OFF or N/A. |
| G | Toggle auto mode. From the ready screen or an un-bent body the snake follows the Hamiltonian cycle. A bent body shows **AUTO BLOCK** until you reset. |
| Bottom speed slider | Scale simulation time from 0.2× to 100000×. The track is logarithmic around 1× at the center. |
| SCENE slider | Adjust the board, interface and all game elements except the snake's upper highlights. |
| SNAKE RIM slider | Adjust only the upper highlights on the snake's head and body. |
| P or Shift+P | Copy the game area and Windows pointer and save the same frame beside the executable as JPEG XR in HDR or PNG in SDR. |
| Esc | Exit |
| Loss of focus | Pause an active game |

The footer groups speed, AUTO, VSync, HDR and FPS in its upper row. The lower
row lists movement, pause, reset, fullscreen, capture, zoom and exit shortcuts.
The FPS counter at the right shows frames presented per second. It updates
every 250 ms and restarts sampling after the window is minimized.

When Windows HDR is active on the current monitor and DXGI supports linear
FP16 scRGB, the game starts in HDR. It falls back to RGBA8 SDR on other
displays and remembers your H key preference across monitors for the session.
The game leaves system display settings unchanged.

Click or drag either track above the board. Both sliders adjust brightness
independently in linear light in HDR and SDR. Each track ranges from **10%**
to **1000%** on a logarithmic scale. Both sliders start at **100%** in the
center. In HDR, 100% preserves the calibrated scene and rim brightness
formerly shown as 219% and 20%. In SDR, 100% uses the calibrated
display-referred look: 0.32 scene exposure with a 1.08 contrast curve,
0.80 for the snake rim, and 0.54 for the apple. Click the center to
restore either default.

The game writes `ScenePercent` and `RimPercent` to
`%LOCALAPPDATA%\PureGpuSnake\settings.ini` only when a drag or click ends
with a changed value. Starting the game or releasing the thumb at its
original position leaves the file untouched. The next launch restores
both percentages. Older `Brightness` and `RimBrightness` settings are
converted to relative percentages within the slider range.

At 100%, the HDR scene uses 21.9% of the original material luminance.
The header and footer use a separate 2x UI gain in HDR. SDR applies the
scene calibration to the chrome instead, so it tracks the HDR reference
without clipping to white. The snake's upper rim uses a 0.6x multiplier
with no luminance cap. With the initial slider settings, the apple
reflection reaches 219 nits and the snake head's upper highlight reaches
about 492 nits in HDR. High settings can exceed the display's peak
brightness. In SDR, the sliders scale the calibrated look; values clip
only when a slider is pushed above the calibrated range.

## Speed and auto mode

The speed slider multiplies the simulation clock in the shader. Its left half
maps 0.2×–1× and its right half maps 1×–100000×, so 0.2× is at the left edge,
1× at the center and 100000× at the right edge.
At 100000× the 50 ms frame limit allows 5,000,000 ms of simulation time,
or up to 71,429 ticks at the shortest 70 ms period. The shader handles whole
milliseconds and the microsecond remainder separately to avoid 32-bit overflow.
It consumes all complete ticks and carries the remainder to the next frame.
The host still caps individual frame deltas at 50 ms after long stalls.

AUTO starts only when the body is an exact contiguous arc of the
Hamiltonian cycle. The ready state satisfies that condition; a body bent by
manual turns reports **AUTO BLOCK**, so auto never drives into itself. Press R,
then G to start again. AUTO uses the same random food placement as manual play.

While the body stays inside the cycle arc from tail to head, AUTO may take a
forward shortcut through the complementary free arc instead of following every
cycle cell. It picks the largest forward step that does not pass the food;
otherwise it advances one cell along the cycle. This keeps every move safe and
eventually covers the full board. A 600-frame 10000× smoke run eats about 3,100
apples. A raw shortest-path BFS was also tested: it ate faster, but could coil
into a dead end around length 850, so it is not used.

The cycle is built for an even number of rows: row 0 goes right, odd rows go
right-to-left and stop at x=1, even rows go left-to-right, and column 0 returns
from the bottom to the start. The initial body at `(300..309, 150)` lies on
the cycle, so G works immediately from READY.

## Capture an image

For an HDR capture, check for **HDR ON** in the footer. Place the pointer
inside the game and press **P**. Keep the pointer there until
**COPIED** appears in the lower row. The clipboard and save results temporarily
replace the capture and zoom hints. **COPY FAILED** indicates a
capture or clipboard error. The game ignores key repeats and additional
requests while a capture is running.

**P** offers matching 8-bit sRGB images in PNG and Windows bitmap (CF_DIB)
formats. HDR captures use tone mapping for both. This keeps chat attachments
in color even when an editor discards PNG color metadata. The original
16-bit image is also available as the custom clipboard format
`Pure GPU Snake HDR PNG` in HDR mode.

The same key press saves a file in the executable directory. With HDR on,
the game writes the FP16 scRGB pixels as a lossless JPEG XR image.
With HDR off or unavailable, it saves the exact sRGB PNG from the clipboard.
The filename starts with the executable name without its extension, followed
by a local timestamp with milliseconds, for example `labs_pure_gpu_snake_big_20261216-002558-813.jxr`.
A numeric suffix prevents overwriting an existing capture. Open the file in
HDR + WCG Image Viewer. The footer shows **JXR SAVED**, **PNG SAVED** or
**SAVE FAILED** alongside the clipboard result.

[src/capture.cpp](src/capture.cpp) uses Windows Graphics Capture on the
game window with cursor capture enabled. This requires Windows 10 version
2004 or later. Windows may briefly outline the window during capture.
The worker crops the title bar and frame. For the HDR clipboard PNG it
converts FP16 scRGB to BT.2020 with the ST 2084 transfer function and
encodes 16 bits per channel. PQ clips at 10,000 nits per channel. Use the
FP16 JPEG XR file to preserve captured values above that range.
In SDR mode it captures BGRA8 and writes a regular 8-bit PNG. The pointer
must be visible inside the client area to appear in the image.

## Trace one frame

Start at `Gpu::submit` in [src/gpu.cpp](src/gpu.cpp). Keep
[shaders/game.h](shaders/game.h) open alongside it. C++ and HLSL compile
the same definitions of `Frame` and `Game`.

```text
windowProc -> play -> Frame (15 x 32 bits) -> root constants at b0
                                             |
                       Dispatch(1, 1, 1) -> Simulate
                                             | write via u0 and u1 (UAV)
                                         Header and grid in GPU memory
                                             | transition UAV -> pixel SRV
                       DrawInstanced(3)  -> DrawGame reads t0 and t1
                                             |
                                      back buffer -> Present -> fence
```

1. **Input.** [src/main.cpp](src/main.cpp) sends a direction, action bits,
   elapsed milliseconds, a seed, a visual clock, fullscreen dimensions,
   VSync, scene and rim brightness offsets, capture status, FPS, the current
   camera zoom and the speed multiplier. The GPU submission
   code fills in the active HDR status.
   Holding a key does not repeatedly enqueue turns. The shader accumulates
   time between frames.
   Each frame contributes at most 50 ms, below the shortest 70 ms tick.
   A long stall therefore slows the game instead of skipping several cells;
   the speed multiplier explicitly asks the shader to run multiple fixed ticks.
2. **Binding.** `Gpu::createState` creates one 1,485,656-byte buffer. The 56-byte
   header and the 185,700 cell slots each have a UAV and a matching SRV.
   The grid UAV also covers a GPU-only ring of 185,700 cell indices.
   The pixel shader and smoke readbacks use only the header and grid.
   `Gpu::createPipelines` declares one descriptor table with a two-descriptor
   UAV range and a two-descriptor SRV range. Bind the heap, set the root
   signature, then bind the table for each stage. The compute shader uses
   `u0` and `u1`; the pixel shader uses `t0` and `t1`. The compute and
   graphics stages each need their own root bindings.
3. **Simulation.** [shaders/simulate.hlsl](shaders/simulate.hlsl) launches
   one group of 1,024 threads. Lane zero consumes the input and frame delta
   once, then advances fixed ticks locally until time runs out, an apple is
   eaten or the game ends. Each ordinary move updates just the tail and head
   cells. The whole group visits the grid only to reset it or place new food.
   After growth, lane zero resumes with the remaining time.
   It writes the header back once at the end of the dispatch.
4. **Drawing.** A resource transition makes the compute writes visible to
   the pixel shader. In [shaders/render.hlsl](shaders/render.hlsl),
   `Fullscreen` derives three vertices from `SV_VertexID`. `DrawGame` maps
   screen pixels through the follow camera and zoom to a cell, draws its shape
   and connects consecutive ages. The score uses the same GPU state and a small
   [bitmap font](shaders/font.hlsli). In fullscreen, the shader centers the
   1280 × 800 canvas and scales both axes equally to keep the cells square.
5. **Presentation.** The texture returns to `PRESENT`. The game buffer decays
   to `COMMON` after the command batch completes and promotes to UAV on its
   next compute access. A fence signaled after `Present` protects allocator
   reuse and final shutdown. Each of the three back buffers has its
   own allocator. The extra buffer lets rendering proceed while a previous
   frame waits for VSync.

## Trace the first apple

Start with Space and keep moving right. The head starts at `(309, 150)` and the
apple at `(314, 150)`. After five 150 ms ticks, the score becomes 1, the length
becomes 11 and the next tick takes 146 ms.

Each occupied cell holds a slot number from 1 to `CELL_COUNT`. Zero means
empty. Slot numbers wrap to 1 after `CELL_COUNT`. At the start of the game
the ten body segments occupy slots 1 through 10.

| Move from the initial state | Vacated slot | Tail slot | Head slot | Length |
| --- | --- | --- | --- | --- |
| Ordinary move | 1 | 2 | 11 | 10 |
| Growth | None | 1 | 11 | 11 |

The ring maps each live slot back to its cell. Each move reads the next
tail from the ring while computing the new head. The new head updates
both the grid and the ring. The shader clears the old tail before writing
the new head, so the head can safely enter that same cell. Growth leaves the tail in place.
`CellAge` computes the distance from the current tail slot plus one for
rendering, including bridges across the wrap boundary.

On growth, each thread scans a subset of free cells and retains the smallest
hash. Two shared `InterlockedMin` operations select the minimum hash and then
the lowest cell index with that hash. This preserves the fixed-seed sequence.
Filling the last cell ends the game immediately.

Three different synchronization mechanisms appear in this example.

| Mechanism | What it guarantees |
| --- | --- |
| Group synchronization | `AllMemoryBarrierWithGroupSync` orders grid accesses around the food scan. `GroupMemoryBarrierWithGroupSync` publishes the chosen cell to lane zero. |
| UAV to pixel SRV transition | The draw can read the writes from this dispatch on the same command queue. |
| Queue fence | The CPU can safely reuse a command allocator or inspect completed test copies. |

The board is 619 × 300 = 185,700 cells. The header keeps a 56-byte stride and
the grid keeps a 4-byte stride, both safely below the 2,048-byte structured
element limit. The compute group is fixed at 1,024 threads. Reset and food placement
use a stride of 1,024 cells per thread. The camera is derived in the pixel shader from
the current head and the zoom, so resizing or zooming does not change the
simulation layout.

## Verify the GPU output

From the repository root with the Visual Studio build above, run the
deterministic smoke test on a private desktop. With Ninja, omit the
`Release/` directory from the executable path for a single-config build.

```powershell
python tests/phys/run_silent.py --exe build/pure-snake-big-check/Release/labs_pure_gpu_snake_big.exe --log build/pure-snake-big-check/smoke.log --timeout 300 -- --smoke --capture
```

[src/smoke.cpp](src/smoke.cpp) verifies the HDR PNG encoder with known FP16
samples. The big-board smoke test checks the initial 619 × 300 state, movement,
growth, pause, reset, queued turns, the top-edge camera clamp, the auto cycle,
a blocked bent body, self-collision and entry into a vacating tail cell.
The 600-frame 10000× replay checks the exact score of 3,149, every body
segment and the FPS readout. A 60-frame replay at 100000× must produce
an identical header and grid with the same seed. The display test exercises both brightness
sliders and the speed slider in windowed and fullscreen modes,
and verifies old and new settings using a temporary file. It also exercises the
mouse-wheel zoom callback. In the SDR pass, `--capture` saves timestamped PNGs
and checks that their bytes match the clipboard PNG.
The smoke test skips Windows
cursor capture and leaves the clipboard untouched. It runs 50 ms frames
in SDR for consistent captures. At checkpoints, `recordReadback` copies the rendered image and
game buffer into a readback allocation. The CPU waits for the fence before
mapping it. The optional `--capture` flag writes `big-ready.ppm`,
`big-playing.ppm`, `big-edge.ppm` and `big-fast.ppm` in the launcher's working
directory beside the executable. The fixed 50 ms test clock supplies the
20 FPS label in these images. The test enables the D3D12 debug layer when available.
