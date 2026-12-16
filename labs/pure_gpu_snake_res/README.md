# Pure GPU Snake Res

Follow the first apple from a key press to a pixel. The CPU owns the window,
collects input, measures time and submits commands. The GPU owns the board,
movement clock, turns, collisions, growth, food placement and scores. The
interactive loop never reads the board back.

The initial client area is 1280 × 800 and scales down on smaller desktops.
The board has 33 columns and 16 rows of 36-pixel squares. The outer frame
leaves 40 pixels on each side.

## Build and play

Use Windows, CMake 4+, a C++23 compiler, a recent Windows SDK and DXC. The
program selects a hardware adapter with D3D feature level 12_0 or newer and
Shader Model 6.0 or newer.

From the repository root, build the lab independently with these commands.

```powershell
cmake -S labs/pure_gpu_snake_res -B build/snake-res
cmake --build build/snake-res --config Release --target labs_pure_gpu_snake_res
```

In CLion, open this directory directly or select `labs_pure_gpu_snake_res` in the
root project with `XX_BUILD_LABS=ON`. The lab has its own DX12 setup and
does not use the engine's `XX_DX_VERSION` setting or headers.

If DXC is missing from the search path, pass `-DSNAKE_DXC=C:/path/to/dxc.exe`
when configuring. [CMakeLists.txt](CMakeLists.txt) compiles HLSL 2021 to
`cs_6_0`, `vs_6_0` and `ps_6_0`. DXC writes byte arrays into generated
headers. The EXE embeds the three shaders, all five PNG images and the icon.
Distribute the EXE alone; it needs no external `snake_res/` directory or
shader files. Changes to files in [resources](resources) rebuild the embedded
resources and relink the EXE.

## Embedded art

WIC decodes five images directly from embedded resource memory at startup.
One GPU copy batch populates RGBA8
textures (about 12.42 MiB of texels before allocation alignment). The CPU
releases staging memory after that batch. The window loads both icon sizes
from the embedded `snake.ico`, which also supplies the EXE's file icon.

| File | Dimensions | Binding | Use |
| --- | --- | --- | --- |
| [sprites.png](resources/sprites.png) | 1024 x 1024 | t2 | Straight-alpha sprite colors |
| [materials.png](resources/materials.png) | 1024 x 1024 | t3 | Aligned material channels |
| [canvas.png](resources/canvas.png) | 1280 x 800 | t4 | Board, frame, mascot, crown, keys and arrows |
| [ui.png](resources/ui.png) | 512 x 256 | t5 | Status panel, tracks, thumbs and play glyph |
| [font.png](resources/font.png) | 96 x 48 | t6 | ASCII glyphs in 16 columns of 6 x 8 cells |
| [snake.ico](resources/snake.ico) | Multi-size | Win32 | Window and taskbar icon |

Replace files in `resources/` and rebuild to update the embedded art.
Keep the dimensions.
For the font, the upper-left 5 x 7 pixels of each cell hold the visible
glyph, selected by ASCII code. The shader reads the red channel.
The UI uses alpha for coverage and brightness to separate accents from ink.

Each sprite slot is 64 x 64 pixels, sampled with integer loads. Rows and
frames start at zero. Pixels outside occupied cells only need the background
and lighting on the board. A small set of timestamps and the previous food
position in the game header drive one-shot effects. The animation clock runs
independently of movement, including while paused.

| Row | Animation | Frames | Frames/s |
| ---: | --- | ---: | ---: |
| 0 | Idle head | 8 | 8 |
| 1 | Moving head | 8 | 12 |
| 2 | Eating | 8 | 20 |
| 3 | Defeat, hold last frame | 16 | 16 |
| 4 | Straight segment | 8 | 12 |
| 5 | Right and down bend | 8 | 12 |
| 6 | Tail pointing toward its right neighbor | 8 | 12 |
| 7 | Apple bob | 12 | 12 |
| 8 | Apple glint | 12 | 16 |
| 9 | Eaten apple sparks | 12 | 24 |
| 10, 11, 12 | Left/down, right/up, left/up bends | 8 each | 12 |

The material channels are red for rim, green for emission, blue for specular
highlights and alpha for snake tint weight. Preserve RGB even when alpha is
zero. A nonzero red value selects the independent rim exposure. Color images
contain sRGB values, and the existing shader handles linear-light gains.
The apple halo and color gradients remain dynamic. Adjacent ages select
connected segments, so a U-turn keeps neighboring lanes separate.

The 124 frames and UI are reproducible with Python 3 and Pillow. Running
`python labs/pure_gpu_snake_res/tools/art.py` overwrites the two atlases,
canvas and UI in the source directory. Back up custom paint first. The font
is an independent bitmap converted from the original lab's glyphs. Neither
Python nor Pillow is required to build or play.

## Controls

| Input | Effect |
| --- | --- |
| Space | Start, pause, resume or retry |
| Arrows or WASD | Start or queue up to two turns |
| R | Reset to the ready screen and keep the session best |
| F | Toggle borderless fullscreen on the current monitor and restore the previous window |
| V | Toggle VSync (on by default). The footer shows the current setting. |
| H | Toggle HDR output for the game (on by default when available). The footer shows ON, OFF or N/A. |
| M | Mute or unmute music and sound effects together. The footer shows SOUND ON or OFF. |
| SCENE slider | Adjust the board, interface and all game elements except the snake's upper highlights. |
| SNAKE RIM slider | Adjust only the upper highlights on the snake's head and body. |
| VOLUME slider | Adjust sound effects from 0% to 100%. Changes apply while dragging and are saved on release. |
| MUSIC slider | Adjust background music from 0% to 100%; the first 80% of the track covers 0% to 20% for fine adjustment. The default is 40%. |
| SPEED slider | Adjust movement from 0.10x to 3.00x. Changes apply while dragging and are saved on release. |
| P or Shift+P | Copy the game area and Windows pointer and save the same frame beside the executable as JPEG XR in HDR or PNG in SDR. |
| Esc | Exit |
| Loss of focus | Pause an active game |

The lower-left FPS counter shows frames presented per second. It updates
every 250 ms and restarts sampling after the window is minimized.

When Windows HDR is active on the current monitor and DXGI supports linear
FP16 scRGB, the game starts in HDR. It falls back to RGBA8 SDR on other
displays and remembers your H key preference across monitors for the session.
The game leaves system display settings unchanged.

Click or drag the SCENE and SNAKE RIM tracks above the board. Both adjust brightness
independently in linear light in HDR and SDR. Each track ranges from **10%**
to **1000%** on a logarithmic scale. Both sliders start at **100%** in the
center. In HDR, 100% preserves the calibrated scene and rim brightness
formerly shown as 219% and 20%. In SDR, 100% uses the calibrated
display-referred look with 0.32 scene exposure with a 1.08 contrast curve,
0.80 for the snake rim, and 0.54 for the apple. Click the center to
restore either default.

The game writes `ScenePercent` and `RimPercent` to
`%LOCALAPPDATA%\PureGpuSnakeRes\settings.ini` only when a drag or click ends
with a changed value. Starting the game or releasing the thumb at its
original position leaves the file untouched. The next launch restores
both percentages. Older `Brightness` and `RimBrightness` settings are
converted to relative percentages within the slider range.

The VOLUME track on the right uses a linear **0% to 100%** range and starts
at 100%, preserving the original sound effect level. MUSIC uses a nonlinear
**0% to 100%** range: the first **80%** of the track covers **0% to 20%**,
and the remaining **20%** covers **20% to 100%**. This reserves most of the
travel for quiet music levels. The midpoint selects 13%; MUSIC still starts
at 40%. Displayed and saved percentages remain the actual playback gain,
so existing settings keep their volume. The SPEED track in the center
uses a linear **0.10x to 3.00x** range in 0.01x increments, starting at 1.00x.
The speed multiplier scales the existing score-based movement rate. It
does not change sprite animation or audio pitch. Skin still ages once per
successful movement, and pausing freezes the movement clock at every speed.

All three controls apply immediately while dragging. Releasing a changed
thumb, losing mouse capture or closing the game saves `Audio/VolumePercent`,
`Audio/MusicPercent` and `Game/SpeedPercent` in the same settings file. Each
changed slider writes only its own value. The next launch restores both
volumes and speed; reset and retry retain them. Missing or invalid settings
use 100% effect volume, 40% music volume and 1.00x speed. Clicking an unchanged
thumb or starting the game does not write settings.

At 100%, the HDR scene uses 21.9% of the original material luminance.
The header and footer use a separate 2x UI gain in HDR. SDR applies the
scene calibration to the chrome instead, so it tracks the HDR reference
without clipping to white. The snake's upper rim uses a 0.6x multiplier
with no luminance cap. With the initial slider settings, the apple
reflection reaches 219 nits and the snake head's upper highlight reaches
about 492 nits in HDR. High settings can exceed the display's peak
brightness. In SDR, the sliders scale the calibrated look. Values clip
only when a slider is pushed above the calibrated range.

## Apples and shedding

The snake starts at length 10 with one red apple on the board. Eaten red
apples are replaced. Every third red apple adds another permanent apple,
so the board holds two after three meals, three after six, and so on.
Apples only spawn in empty cells. If the board is crowded, missing apples
wait for a later move to free space.

Reaching length 25 sheds the trailing 15 segments in place and keeps the
leading 10, including the head. The amber shell is an obstacle: touching
an intact segment ends the game. Each shell stays intact for 20 successful
movements. Starting with movement 21, one segment per movement rots from
its tail end and turns into edible green flakes. Paused frames and animation
time do not advance decay. Different shells decay independently.

Eating a rotten segment removes it, adds one segment and one point, and can
trigger another shed. It does not advance the red apple bonus. Rotten
segments remain until eaten. The header shows current length, apple count,
and progress toward the next extra apple. Reset and retry clear all shells
and restore one apple while preserving the session best.

## Music and sound effects

An original 32-second chiptune loops at 120 BPM. Its 16-bar arrangement combines
a bright melody, arpeggiated chords, bass, kick, snare and quiet hi-hats, with
a variation in the second half. It starts when the game opens and continues
across the ready screen, play, pause, reset and retry. Game speed does not
change the music tempo. Note envelopes and zero-valued loop endpoints avoid
clicks at the loop boundary.

Twelve short retro effects cover start/retry, quiet movement ticks, executed
turns, eating red apples, the extra-apple bonus, shedding, the first rotten
segment of each shell, eating rotten skin, pause, resume, reset and collision.
Rejected turns and idle frames stay silent. Bonus and shedding effects take
priority over the ordinary eating sound when they happen together.

[src/audio.cpp](src/audio.cpp) synthesizes music and effects as 48 kHz, 16-bit
mono PCM at startup and plays separate voices through Windows XAudio2. There
are no extra audio files or downloads. Attack and release envelopes soften
the tones, and movement ticks use a lower volume than milestone effects.
If no audio output is available, the game continues without sound.

Effects route through a stereo submix with equal-power panning. The leftmost
board column maps to -1, the center to 0 and the rightmost to +1, using
`pan = 2 * column / (COLS - 1) - 1`. Movement, turns, eating and shedding
capture the new head position; collisions use the impact column. Skin decay
uses the decaying segment's position. Each event keeps its own position even
when later simulation substeps move the snake again. Music stays centered.
`Audio::play(events, pan)` also accepts an explicit floating-point pan, clamps
it to [-1, 1] and centers non-finite values. `Audio::play(SoundEvents)` accepts
an independent pan for each event. Reused voices receive a fresh pan before
each effect starts.

The VOLUME slider changes an effects submix; MUSIC changes the looping music
voice. Neither changes the other channel or the system volume. Zero effect
volume stops new effects from being queued; zero music volume silences the
loop while its playback position keeps advancing. The **M** toggle stops
active effects and pauses the music cursor while retaining both chosen
volumes. Unmuting resumes the same music position and plays only new effect
events. The mute setting is stored as `Audio/Muted` in the same
`%LOCALAPPDATA%\PureGpuSnakeRes\settings.ini` file as the display settings;
starting the game does not create or rewrite the file.

The GPU emits a fresh 32-bit sound event mask and twelve emitting columns
each dispatch. Two 52-byte readback buffers accompany the existing
back-buffer slots. The CPU polls
completed copies and drains a slot before reusing it, without adding a
fence wait or reading the board. Repeated event types are coalesced using
their latest emitting position, ordered by submission fence value. The
standalone benchmark leaves this event readback disabled.

The smoke test checks all twelve effect waveforms, all sixteen music bars,
peak levels and loop endpoints. A short music excerpt tests repeated XAudio2
loop playback, independent channel gains and mute/resume while the mastering
voice stays fixed at zero volume. Runs under `run_silent.py` also force
zero output volume, since an isolated desktop shares the system audio
endpoint. These checks never play through the speakers or change system
volume. Stereo tests check left, center and right routing, equal power,
independent effect positions and voice reuse. GPU tests check event timing,
asynchronous position delivery and position retention across substeps. The
display test checks the mute key, ignored repeats and saved preference.

## Capture an image

For an HDR capture, check for **HDR ON** in the footer. Place the pointer
inside the game and press **P**. Keep the pointer there until
**COPIED** appears under the HDR control. **COPY FAILED** indicates a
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
by a local timestamp with milliseconds, for example `labs_pure_gpu_snake_res_20261215-192548-860.jxr`.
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
windowProc -> play -> Frame (17 x 32 bits) -> root constants at b0
                                             |
                       Dispatch(1, 1, 1) -> Simulate
                                             | write via u0 and u1 (UAV)
                                         Header and grid in GPU memory
                                             | transition UAV -> pixel SRV
                       DrawInstanced(3)  -> DrawGame reads t0 through t6
                                             |
                                      back buffer -> Present -> fence
```

1. **Input.** [src/main.cpp](src/main.cpp) sends a direction, action bits,
   elapsed milliseconds, a seed, a visual clock, fullscreen dimensions,
   VSync, scene and rim brightness offsets, capture status, FPS, mute status,
   effect volume, music volume and speed. The GPU submission
   code fills in the active HDR status.
   Holding a key does not repeatedly enqueue turns. The shader accumulates
   time between frames.
   Each frame contributes at most 50 ms of real time. The shader multiplies
   that delta by the selected speed and accumulates simulation time in
   hundredths of a millisecond, preserving fractional time even at 0.10x.
   Up to three movement passes handle a 50 ms frame at 3.00x and the fastest
   70 ms base tick. Each pass updates the grid, checks collisions and applies
   growth, shedding and decay before the next. Input edges are consumed
   only in the first pass. Sprite animation uses the independent visual clock.
2. **Binding.** `Gpu::createState` creates one 2,228-byte buffer. The 116-byte
   header and the 528 tagged cells each have a UAV and a matching SRV.
   `Gpu::createPipelines` declares one descriptor table with a two-descriptor
   UAV range and a seven-descriptor SRV range. Bind the heap, set the root
   signature, then bind the table for each stage. The compute shader uses
   `u0` and `u1`. The pixel shader reads `t0` through `t6`. The compute and
   graphics stages each need their own root bindings.
3. **Simulation.** [shaders/simulate.hlsl](shaders/simulate.hlsl) launches
   one group of 528 threads. Each thread owns the cell whose index is
   `y * 33 + x`. Thread zero decides the next move. All threads update their
   cells from a shared snapshot. See the example below.
4. **Drawing.** A resource transition makes the compute writes visible to
   the pixel shader. In [shaders/render.hlsl](shaders/render.hlsl),
   `Fullscreen` derives three vertices from `SV_VertexID`. `DrawGame` uses
   pixel coordinates to find a cell, draw its shape and connect consecutive
   ages. The score uses the same GPU state and a small
   [bitmap font](resources/font.png). In fullscreen, the shader centers the
   1280 × 800 canvas and scales both axes equally to keep the cells square.
5. **Presentation.** The texture returns to `PRESENT`. The game buffer decays
   to `COMMON` after the command batch completes and promotes to UAV on its
   next compute access. A fence signaled after `Present` protects allocator
   reuse and final shutdown. Each back buffer has its own allocator.
6. **Sound.** Interactive play copies `Game::soundEvents` and its twelve
   emitting columns after drawing. `Gpu::takeSoundEvents` reads completed
   52-byte copies and maps the columns to pan values. `Audio::play`
   selects and submits the corresponding panned effect. Movement, collisions and
   apple placement still run entirely in the compute shader.

## Trace the first apple

Start with Space and keep moving right. The head starts at `(16, 7)` and the
apple at `(21, 7)`. After five 150 ms ticks, the score becomes 1, the length
becomes 11 and the next tick takes 146 ms.

Each live cell stores its remaining lifetime in ticks. Consider a three-segment
snake moving right. The two outcomes below start from the same four cells.

| Situation | Tail side | Middle | Old head | Destination |
| --- | ---: | ---: | ---: | ---: |
| Before | 1 | 2 | 3 | 0 |
| Ordinary move | 0 | 1 | 2 | 3 |
| Eating an apple | 1 | 2 | 3 | 4 |

On an ordinary move the old tail vacates its cell. This is why `Decide`
rejects live ages above 1. On growth, every live cell keeps its age.
Each remaining empty cell proposes a hash with its index in the low ten
bits. `InterlockedMin` picks one proposal for each missing apple. If none
arrive, remaining apples wait for space instead of replacing occupied cells.

The upper four bits of a cell distinguish apples, solid skin and rotten skin
from live ages. Skin keeps its original segment age in bits 0..7, its decay
countdown in bits 8..15, and a shell ID in bits 16..27. Shedding remaps the
leading live ages to 1..10 and tags the other 15 cells as skin. Solid skin
counts down once per movement, including moves that eat food. A countdown
of one becomes edible on the upcoming move, before collision is decided.
Rendering connects consecutive ages only within the same live snake or shell.

Three different synchronization mechanisms appear in this example.

| Mechanism | What it guarantees |
| --- | --- |
| `GroupMemoryBarrierWithGroupSync` | All threads in the group finish a shared-memory phase before the next begins. Even paused threads must reach each barrier. |
| UAV to pixel SRV transition | The draw can read the writes from this dispatch on the same command queue. |
| Queue fence | The CPU can safely reuse a command allocator or inspect completed test copies. |

For a larger board, check two independent limits. A structured element
can occupy at most 2,048 bytes. Separate views keep the header stride at
116 bytes and the grid stride at 4 bytes. A group can contain at most 1,024 threads. To synchronize
multiple groups, split the phases into dispatches with resource barriers.

## Verify the GPU output

From the repository root with the Visual Studio build above, run the
deterministic smoke test on a private desktop. With Ninja, omit the
`Release/` directory from the executable path for a single-config build.

```powershell
python tests/phys/run_silent.py --exe build/snake-res/Release/labs_pure_gpu_snake_res.exe --log build/snake-res/smoke.log --timeout 30 -- --smoke --capture
```

[src/smoke.cpp](src/smoke.cpp) checks animation, event timing and independent brightness scaling in SDR and, when
available, HDR. It verifies the HDR PNG encoder with known FP16 samples.
The display test exercises slider callbacks in windowed and fullscreen modes
and verifies old and new settings using a temporary file.
With HDR enabled, `--capture` writes the initial GPU readback to
`hdr-ready.png` and a timestamped JXR file.
The test decodes the JXR and compares every FP16 component to the original.
In the SDR pass, `--capture` saves a timestamped PNG and checks that its
bytes match the clipboard PNG.
The smoke test skips Windows
cursor capture and leaves the clipboard untouched. It then runs 50 ms frames
in SDR for consistent captures. At checkpoints, `recordReadback` copies the rendered image and
game buffer into a readback allocation. The CPU waits for the fence before
mapping it. Additional fixtures upload deterministic boards only during the
smoke test, then exercise the actual compute shader. They check the third,
sixth and ninth red apple bonuses, the 25-to-10 shed, the 20-movement delay,
gradual decay, solid and edible collisions, repeated sheds, pause, reset and
apple placement on a full board. The interactive loop never uploads a board.
Speed tests cover the full multiplier range, submillisecond accumulation,
three moves in one frame, queued turns, pause, collision and shedding at 3.00x.
The display tests exercise all five sliders, including exact setting reloads,
limits, unchanged thumb clicks, delayed saving and dragging across other tracks.
The two audio tracks also verify that adjusting music preserves the effect volume.
The optional `--capture` flag writes `ready.ppm`, `playing.ppm`, `paused.ppm`,
`lost.ppm`, `apples.ppm`, `shed.ppm` and `rotten.ppm` in the launcher's working
directory beside the executable. The test enables the D3D12 debug layer
when available.


## Reproduce the GPU comparison

Build the resource version above. Configure a second build with
`SNAKE_RES_BASELINE=ON` to use the original sibling lab's unmodified HLSL
and shared game layout with the same D3D12 submission and query code.
That build only runs the benchmark. Use these commands from the repository root.

```powershell
cmake -S labs/pure_gpu_snake_res -B build/snake-res-base -DSNAKE_RES_BASELINE=ON
cmake --build build/snake-res-base --config Release --target labs_pure_gpu_snake_res
python tests/phys/run_silent.py --exe build/snake-res-base/Release/labs_pure_gpu_snake_res_baseline.exe --log build/snake-res-base/bench.log --timeout 45 -- --benchmark
python tests/phys/run_silent.py --exe build/snake-res/Release/labs_pure_gpu_snake_res.exe --log build/snake-res/bench.log --timeout 45 -- --benchmark
```

D3D12 timestamps bracket the dispatch, resource transitions and fullscreen
draw through the return to PRESENT. The interval excludes startup, PNG
decoding, initial uploads, query resolution, CPU work and DXGI Present.
VSync is off. The hidden window keeps its size while the back buffers switch
between the fixed canvas and 3840 x 2160. HDR runs only on a compatible
display. Each 256-frame replay uses an 8 ms simulation step, seed 1234,
the first apple and a turn. Each case discards two warmup replays and
measures ten more, with one read of timestamp results per batch.

### Release measurements on AMD Radeon RX 9070

These historical measurements predate the multiple apples and shedding rules.

Five runs per version, alternating the launch order in each pair. The table
shows the median of five per-run medians and the median of five per-run
95th percentiles, in microseconds. Each run has 2,560 measured frames per
case. Negative changes mean less GPU time.

| Output | Original median | Resource median | Change | Original p95 | Resource p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1280 x 800 HDR | 38.40 | 27.88 | -27.4% | 39.28 | 28.48 |
| 1280 x 800 SDR | 36.76 | 31.56 | -14.1% | 39.40 | 32.16 |
| 3840 x 2160 HDR | 177.88 | 157.68 | -11.4% | 208.96 | 168.92 |
| 3840 x 2160 SDR | 199.96 | 209.76 | +4.9% | 244.20 | 222.04 |

This compares the entire visual change, including the font, UI and
background, on a short snake of 10 to 11 segments. The 4K SDR run medians
overlap (195.64 to 210.40 vs. 201.40 to 216.60 microseconds). GPU clocks
and background activity can affect the result. These measurements do not
predict presented FPS, startup time or performance on a full board.
