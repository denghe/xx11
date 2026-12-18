# Pure GPU Snake Res Lang Joy Spine

## Live Spine foliage

Each run scatters four grass species and two flower species over a 35 x 19-cell
foliage field that extends one cell past each board edge. The visible board is
a crop of that field, so plants may root outside it and blades are cut at the
board border instead of piling up along it. Foliage is composited onto the lit
tiles of every cell, including occupied cells, and each plant is depth-sorted
against snakes, apples and trees by screen Y. A plant's Y is its rig root bone;
an occupant's Y is its bottom pivot: the bottom of a snake cell's contiguous
vertical run in the same column, the cell bottom for horizontal snake pieces,
apples and skin, and the 3x3 block bottom for the tree. A root below a pivot
draws in front of that occupant, and a root above it stays behind. Roots in the
bottom apron sit below the board edge, so they sort in front of bottom-row
occupants while the crop keeps every root off the board; only their blades
cover the snake's lower edge. Grass in cells between the segments of a vertical
run stays behind the whole snake, while grass in empty cells below each
horizontal section of a bent snake still covers that section's lower edge.
Each plant picks a field cell independently, so several plants can share a
tile, and blades may cross cell borders to cover the seams. Setup bounds span
6% to 11% of a cell along the longer axis, and each plant multiplies that fit
by a random 0.5 to 1 size factor, so foliage spans 3% to 11% of a cell. Each
plant also gets a random brightness multiplier from 80% to 120% and a random
hue offset up to ±40% of a quarter turn (about ±36°), seeded by its random
phase, so nearby blades vary in tone and lightness. Foliage density is fixed at
20,000 plants and every plant is placed once per run; placement, playback speed
and phase never depend on the stage. The crop keeps roughly 84% of them inside
the board. Plant scale follows the campaign: the six fixed stages start at 20% and add
80 percentage points per stage (20%, 100%, 180%, 260%, 340%, 420%), and the
endless stage keeps 300% plus 10% per snake level, capped at 800% from level 51.
The pause panel has no foliage sliders, so the meadow is entirely stage driven.
The application registers the Spine allocator before opening embedded atlases.
The shared [binary reader](../gpu_spine38/binary.cmake) preserves the original
Spine 3.8 keys and Bezier control points from the six idle clips. Setup bounds
fit each species to a cell. No animation frames or poses are baked.

Each compute thread evaluates one plant with the shared
[Spine evaluator](../gpu_spine38/spine.hlsl). The vertex shader skins all
meshes in draw order. Each instanced draw repeats a group of 32 plants.
One optional draw handles the remainder. At zero plants the renderer clears
the layer and skips both animation and drawing. The foliage pass renders two
targets at twice the grid resolution, covering the visible board: a premultiplied
color layer (t9) and an R16_UNORM layer holding the front-most plant root Y per
pixel over the field height (t10), combined with max blending. The vertex shader
maps the field into the board crop and the rasterizer clips the apron, so the
targets stay board-sized. The
board shader uses both in SDR and HDR. The visual clock
runs independently of snake movement. Plants never enter the game state or save
file.

Smoke tests fix the scatter seed, compare the default 1,000 plants against
Spine C++ at three times and check motion on empty tiles. They also verify
coverage across batch boundaries up to 100,000, confirm foliage stays visible in
occupied cells, check that grass rooted above an occupant's pivot stays behind
it while grass rooted below draws over its lower edge, verify occlusion at the
default 800% scale, confirm a vertical snake keeps upper segments clean while a
U-shaped snake receives front grass on both horizontal rows, check that
bottom-row grass draws over a bottom-row snake at the default and maximum
counts and that no root paints over it at minimum scale, fills the seams at
maximum density, counts the meadow coverage of every stage frame and asserts it
grows stage after stage, and clears
the layer again. Interactive play keeps the transforms on the GPU.

## Gamepad controls

Use the D-pad or left stick to turn. B or Start starts, pauses, or retries
the game. Press X during play to freeze the board or resume without opening the menu. Hold A during play to rewind. Safety mode and Sound are menu actions without dedicated shortcuts.
These labels follow the Xbox layout. Release the controls after connecting a
pad or returning to the game window to enable input.

Pause focus starts on Restart game. Use the D-pad, left stick, WASD or
arrow keys to navigate. Up and Down cycle through both columns. LB and RB
jump to the corresponding row in the left and right columns. Tab switches
columns. From the last slider of either column, switching right selects Restore defaults. Left and Right switch columns on non-slider items
and adjust the selected slider. Hold to accelerate. Changes apply immediately and
save on release. A, Enter or Space confirms the current item without moving focus.
B, Start or Esc closes the menu and leaves the board frozen. Select (Back/View) takes a screenshot.

Hints start in keyboard mode. A fresh controller input switches the footer
and prompts to controller icons. A new key press or disconnecting the last
controller restores keyboard hints. Mouse clicks, key repeats and idle
connections leave the hints unchanged. Keyboard-only shortcuts stay visible.

The Windows build supports XInput and mapped DirectInput controllers. It
loads the compressed mapping database from the executable at startup.
To refresh the database, run `python tools/update_mappings.py` from this
directory with Python 3.14+ and rebuild. Ordinary builds work offline.

## Game architecture

Follow the first apple from a key press to a pixel. The CPU owns the window,
collects input, measures time and submits commands. The GPU owns the board,
movement clock, turns, collisions, growth, food placement and scores. Each completed GPU state reaches the CPU for sound, autosave and undo.

The initial client area is 1280 x 800 and scales down on smaller desktops.
The board has 33 columns and 17 rows of 36-pixel squares. The outer frame
leaves 40 pixels on each side.

## Language

The initial language follows the Windows user interface language. All Chinese
variants select Simplified Chinese. Other languages select English. Click
the Chinese or US flag at the right end of the header to change language immediately.
The selection persists in `[Interface]` as `Language=zh-CN` or `Language=en`.
Set `Language=auto` to follow Windows again.

[labels.h](shaders/labels.h) contains both translations and their shader IDs.
At startup [atlas.cpp](src/atlas.cpp) rasterizes the distinct characters at
128 px using DirectWrite and installed fonts. Each 160 px tile includes padding.
English labels and keys use Segoe UI Semibold with proportional advances.
Chinese uses regular weight. Numeric readouts use fixed-width Consolas Bold.
UI labels share the wordmark white level. Colored readouts match its linear
luminance while retaining their status colors. Layout coordinates remain in
32 px units so higher raster resolution does not change text size.
The bottom rows map label IDs and horizontal positions to glyph coordinates.
The shader averages a 4 x 4 grid of bilinear coverage samples per pixel
from the R8 atlas at t7. Lookup rows use exact integer reads. No system
font files are embedded. A missing Chinese glyph falls back to the English
label. Numbers, score popups and keycaps use the same atlas. Only the GPU SNAKE logo retains the bitmap font.

## Build and play

Use Windows, CMake 4+, C and C++23 compilers, a recent Windows SDK and DXC. The
program selects a hardware adapter with D3D feature level 12_0 or newer and
Shader Model 6.0 or newer.

From the repository root, build the lab independently with these commands.

```powershell
cmake -S labs/pure_gpu_snake_res_lang_joy_spine -B build/snake-joy-spine
cmake --build build/snake-joy-spine --config Release --target labs_pure_gpu_snake_res_lang_joy_spine
```

In CLion, open this directory directly or select `labs_pure_gpu_snake_res_lang_joy_spine` in the
root project with `XX_BUILD_LABS=ON`. The lab has its own DX12 setup and
does not use the engine's `XX_DX_VERSION` setting or headers.

If DXC is missing from the search path, pass `-DSNAKE_DXC=C:/path/to/dxc.exe`
when configuring. [CMakeLists.txt](CMakeLists.txt) compiles HLSL 2021 to
`cs_6_0`, `vs_6_0` and `ps_6_0`. DXC writes byte arrays into generated
headers. The EXE embeds six shaders, eleven PNG images, six atlas and skeleton pairs and the icon.
The EXE also links the repository's LMDB library and embeds the OpenLDAP
license and copyright notice as resources. The EXE runs without external
assets, shaders or an LMDB DLL. Changes to files in [resources](resources) rebuild the embedded
resources and relink the EXE.

## Embedded art

WIC decodes eleven images directly from embedded resource memory at startup.
One GPU copy batch uploads the board and plant RGBA8 textures, the R8 glyph
atlas and the R16_UNORM distance fields (7.03 MiB) before allocation alignment. The CPU
releases staging memory after that batch. The window loads both icon sizes
from the embedded `snake.ico`, which also supplies the EXE's file icon.

| File | Dimensions | Binding | Use |
| --- | --- | --- | --- |
| [sprites.png](resources/sprites.png) | 1024 x 1024 | t2 | Straight-alpha sprite colors |
| [materials.png](resources/materials.png) | 1024 x 1024 | t3 | Aligned material channels |
| [canvas.png](resources/canvas.png) | 1280 x 800 | t4 | Board, frame, mascot, crown, keys and arrows |
| [ui.png](resources/ui.png) | 512 x 256 | t5 | Status panel, tracks, thumbs and play glyph |
| [font.png](resources/font.png) | 96 x 48 | t6 | ASCII glyphs in 16 columns of 6 x 8 cells |
| Generated glyph atlas | 2560 x 2658 | t7 | DirectWrite glyphs and lookup rows |
| Generated distance atlas | 1920 x 1920 | t8 | Signed sprite distances |
| Live foliage | 2376 x 1224 | t9 | Premultiplied RGBA8 |
| Foliage root depth | 2376 x 1224 | t10 | R16_UNORM front-most plant root Y over the field height |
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
independently of movement while the pause menu is open. Space freezes the visual clock during play.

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
| 13 | Swaying apple tree across nine cells | 16 | 8 |

The material channels are red for rim, green for emission, blue for specular
highlights and alpha for snake tint weight. Preserve RGB even when alpha is
zero. A nonzero red value selects the independent rim exposure. Color images
contain sRGB values, and the existing shader handles linear-light gains.
The apple halo and color gradients remain dynamic. Adjacent ages select
connected segments, so a U-turn keeps neighboring lanes separate.

The 140 frames and UI are reproducible with Python 3 and Pillow. Running
`python labs/pure_gpu_snake_res_lang_joy_spine/tools/art.py` overwrites the two atlases,
canvas and UI in the source directory. Back up custom paint first. The font
is an independent bitmap converted from the original lab's glyphs. Neither
Python nor Pillow is required to build or play.

## Controls

| Input | Effect |
| --- | --- |
| Space | Start, freeze or resume play, retry, or confirm the selected menu item |
| Esc | Open the pause menu from play or a frozen frame, or close it and stay frozen |
| Arrows or WASD | Steer while moving automatically. With safety on, hold to move and release to stop. Direction keys also dismiss a Space-frozen frame without adding a footer hint. |
| Safety mode | Toggle safety. A new profile starts with safety off. |
| Backspace, E or Q | Tap to rewind one move. Hold to repeat after at least 150 ms, then rewind at the selected speed. The same timing applies to the footer button and gamepad. |
| Restart game menu item | Reset to the ready screen and keep the session best |
| F or Fullscreen menu item | Toggle borderless fullscreen on the current monitor and restore the previous window |
| VSync menu item | Toggle VSync (on by default). The pause panel shows the current setting. |
| HDR menu item | Toggle HDR output for the game (on by default when available). The pause panel shows On, Off or N/A. |
| Sound menu item | Mute or unmute music and sound effects together. The pause panel shows Sound On or Off. |
| Restore defaults | Apply and save all four slider defaults while paused. Game progress, language and toggles stay unchanged. |
| Brightness slider | Adjust the board, interface and all game elements except the snake's upper highlights. |
| Effects volume slider | Adjust sound effects from 0% to 200%. Changes apply while dragging and are saved on release. |
| Music volume slider | Adjust background music from 0% to 100%; the first 80% of the track covers 0% to 20% for fine adjustment. The default is 20%. |
| Speed slider | Scale movement from 0.10x to 2.00x on the stage and level pace. Changes apply while dragging and are saved on release. |
| Select, P or Shift+P | Copy the game area and Windows pointer and save the same frame beside the executable as JPEG XR in HDR or PNG in SDR. |
| Exit game | Open a confirmation dialog with Cancel selected. |
| Window close button or Alt+F4 | Exit |
| Loss of focus | Pause an active game |

Press Space or gamepad X during play to freeze the board at full brightness, including
Spine plants and sprite animations. Press Space, X on the gamepad or any direction key to
continue; the footer does not add a direction-key hint. The
pause and fullscreen hints also accept clicks. Esc opens the pause panel
from either view. Closing the panel always leaves the board frozen until a new resume or direction input. Saved frozen games reopen with the pause panel visible.

Press Esc during play to open the pause panel. The left column contains
Restart game, Safety mode and four sliders. The right column contains
Fullscreen, Sound, VSync, HDR, Exit game and Restore defaults. The footer shows Space before play and both Esc and Space during play, alongside P and the Backspace, E and Q shortcuts
or B, Select and A for pause/resume, screenshot and undo, including while paused.
Focus cycles through the twelve panel items. The dimmed header and footer ignore mouse clicks and hover.
Enter, Space or A confirms
the current item and Esc or B leaves the panel.

Select Restart game, Restore defaults or Exit game and press A, Enter or Space. All three dialogs default to
Cancel. Select the action on the right and confirm again to proceed.
Restarting clears the current round and rewind history while keeping the session best. B and Esc cancel.
Both choices also accept mouse clicks. Confirmed exit follows the usual
window close path so the game can flush pending progress.

Holding Backspace, E, Q or the undo button temporarily hides the panel and shows
the board at playing brightness. Release to restore the panel while staying
paused. Dragging brightness keeps the panel visible and
removes the pause dimming from the exposed board, header and footer until release.
Outside the pause menu, each footer key and its label share a clickable area that lights up on hover.
Direction buttons work like the arrow keys. The number in the upper-left corner shows
frames presented per second. It updates
every 250 ms and restarts sampling after the window is minimized.

When Windows HDR is active on the current monitor and DXGI supports linear
FP16 scRGB, the game starts in HDR. It falls back to RGBA8 SDR on other
displays and remembers your HDR preference across monitors for the session.
The game leaves system display settings unchanged.

Brightness, effects volume and speed have centered defaults.
Music keeps its fine adjustment range. A triangle below each track marks its default.
Dragging within five logical pixels snaps the slider to that value.
Clicking or adjusting Effects volume previews the white apple sound at
the current gain, at most once every 220 ms. Mute and zero volume suppress
the preview.

Brightness adjusts brightness in linear light from **10% to 1000%** on a
logarithmic scale. The snake rim stays at its calibrated brightness.
Apple glow radius and brightness independently control the halos and reflected
light from apples and edible skin. Both span **0% to 200%**
with defaults of 71% radius and 17% brightness. Setting either to 0% hides the halos. Brightness leaves
the surface colors intact. At 100% radius the falloff extends to 72
canvas pixels outside the contour. At 200% it reaches 144 pixels.
HDR board apples retain their 1.6x material gain. Edible skin keeps its
pearl shading when paused.

At startup, [fields.cpp](src/fields.cpp) uses the sprite alpha masks to
compute signed Euclidean distances. Each 160 x 160 tile samples at one
canvas pixel near the silhouette and three pixels in the outer skirt.
The tiles cover apple animation frames, live head and tail frames, turns,
straight segments and torn skin variants. The skin cuts and the rendered
art use the same hash. Straight and corner body frames share silhouettes.

After each simulation step the GPU bins nearby emitters per cell. The
pixel shader composes the local fields for the current pose. Apples use a two-pixel edge, a twelve-pixel inner glow
and a soft skirt. Higher tiers emphasize the inner light. Each apple
adds its weighted color and scalar energy. Edible skin contributes once
using a smooth union of contour distances. The halo response divides
the combined color by 1 + k times total energy, with k = 1.38 for linear
scRGB and k = 1.65 for encoded SDR. This bounds the result even when a
large number of apples overlap. The live snake uses
a smooth union with a blend width that tapers at the outer boundary.
Colors of neighboring coils blend by squared distance falloff.

### Reflected apple light

Each apple casts its tier color onto the board, foliage, edible skin
and live snake. The pixel shader reuses the current animated sprite
distance and the Apple glow radius. The light pulses with the fruit.
Setting the radius to zero disables apple reflections and food halos.

The emitter hue has a neutral component and a target relative luminance
of 0.070 plus 0.055 per tier. This keeps blue above green and red above
orange at equal distance. The shader averages the incident colors with
distance and tier weights. The combined coverage is one minus the product
of the uncovered fractions. This varies smoothly across a dense group. Material-specific
responses preserve the snake rim, eyes and highlights. Apple reflections
remain independent of the Snake glow control. No additional texture,
render pass or save data is needed.

### Edible skin lighting and tree exposure

The union of edible skin fields emits one pulsing white light. It uses
the white apple falloff on the board, with a stronger reflection on tree
foliage and live scales. The smoothly merged contour controls intensity, even
where multiple strips run alongside each other. Nearby apple light reduces
the white contribution. The shell keeps its own pearl shading and never
lights itself. Solid skin emits no light.

The tree uses a 600-nit material white before HDR scene scaling. SDR
lifts the painted midtones while preserving the darkest and brightest
endpoints. Both adjustments precede reflected light.

### Reflected prism light

Starting with the endless stage, each live segment emits its current spectrum
color.
The compute shader gathers light within two cells on each axis while it
bins distance fields. It normalizes overlapping contributions to limit
the brightness in tight coils. Each list header packs its count into the
low byte and the local RGB sample into the three remaining bytes. This
uses 6,732 bytes of additional group shared memory and no new texture,
dispatch, readback or saved state.

The pixel shader interpolates those samples across the board. Tile
contrast, foliage color and pearl grain determine how much light is
reflected. SDR and HDR have separate response scales. The light does
not tint apple pickups, solid skin or the HUD. Prism speed controls the
moving colors. Snake glow scales both the reflected light and the
contour halo. In the endless stage the halo also grows in width and
brightness with the level.

Foliage density is fixed at 20,000 plants over the field, so the pause panel
offers no count control. Plant scale follows the campaign from `game.h`:
`GrassScaleForStage` returns 20% plus 80 percentage points per fixed stage
(20%, 100%, 180%, 260%, 340%, 420%) and, in the endless stage, keeps 300% plus
10% per level, capped at 800% from level 51. The vertex shader multiplies every plant
around its root by that value. Grass and
occupants are depth-sorted per pixel: the foliage layer stores each pixel's
front-most root Y over the foliage field height, and the board shader compares
it with the cell's bottom pivot (or the bottom of a contiguous vertical snake
run). Roots larger than the pivot draw in front and smaller roots stay behind.
Plants scatter over the field, which extends one cell past each board edge; the
board crops it, so bottom-row front grass roots below the board edge and only
its blades enter the board.

Movement pace uses the same shape: `StageSpeedPercent` returns 50% plus 50/6
percentage points per fixed stage (50%, 58%, 66%, 75%, 83%, 91%) and, in the
endless stage, 100% plus one point per level, capped at 300% from level 201.
The speed slider is a multiplier from 0.10x to 2.00x on that pace, so both
multiply into the shared `PACE_MAX` of 300%, the fastest the fixed-tick
accumulator allows at one step per frame. The diamond under the speed thumb
marks where the stage and level put the actual pace; the value text keeps the
slider's own setting. Rewind repeats follow the slider alone.

The game saves `Display/ScenePercent` in
`%LOCALAPPDATA%\PureGpuSnakeResLang\settings.ini`. Legacy
`Display/GrassCount` and `Display/GrassScalePercent` keys are ignored rather than
reviving hidden controls. Existing glow and prism
speed settings are still read. Restoring slider defaults
leaves those settings unchanged. The game converts older `Brightness` values to relative
scene percentages and ignores legacy rim settings.

The Effects volume track uses a linear **0% to 200%** range and starts
at 100%, preserving the original sound effect level. Music volume uses a nonlinear
**0% to 100%** range: the first **80%** of the track covers **0% to 20%**,
and the remaining **20%** covers **20% to 100%**. This reserves most of the
travel for quiet music levels. The midpoint selects 13%; Music volume still starts
at 20%. Displayed and saved percentages remain the actual playback gain,
so existing settings keep their volume. The Speed track in the center
uses a **0.10x to 2.00x** range, starting at 1.00x, and multiplies the pace the
current stage and level set.
With safety off, the snake advances automatically at the selected speed
during play. Rapid taps are queued in order, one turn per step. For example, while
moving right, tap Up then Left to turn up on the next step and left on
the following step. Repeated and opposite directions are ignored relative
to the last queued turn. Releasing all keys keeps the snake moving forward.
With safety on, each valid press takes one immediate step, even when
tapping the same direction faster than the selected speed. The first repeat waits
for at least 150 ms, or one movement interval at slower speeds.
Further repeats follow the selected speed. Releasing all directions stops movement,
including the tree and skin clocks. Safety checks walls, the live body,
solid skin and the tree before committing a move. A blocked direction
sounds once until released or changed. A blocked move consumes no history,
leaves the board unchanged and does not advance decay or fruit production.
With safety off a fatal move ends the round.

At 1.00x the interval between moves follows the stage and level pace rather than
the score, length or food: 300 ms on the first stage up to 150 ms from the
seventh. Only the Speed slider and the pace change the movement rate. Neither
changes sprite animation or audio pitch. Skin still ages once per
successful movement, and pausing freezes the movement clock at every speed.

All three controls apply immediately while dragging. Releasing a changed
thumb, losing mouse capture or closing the game saves `Audio/VolumePercent`,
`Audio/MusicPercent` and `Game/SpeedPercent` in the same settings file. Each
changed slider writes only its own value. The next launch restores both
volumes and speed; reset and retry retain them. Missing or invalid settings
use 100% effect volume, 20% music volume and 1.00x speed. Clicking an unchanged
thumb or starting the game does not write settings.

At 100%, the HDR scene uses 21.9% of the original material luminance.
The header and footer use a separate 2x UI gain in HDR. SDR applies the
scene calibration to the chrome instead, so it tracks the HDR reference
without clipping to white. The snake's upper rim uses a 0.6x multiplier
with no luminance cap. With the initial slider settings, the apple
reflection reaches 350 nits and the snake head's upper highlight reaches
about 494 nits in HDR. High settings can exceed the display's peak
brightness. In SDR, the scene slider scales the calibrated look. High values can clip highlights.

## Stages and the endless seventh

The run is a six-stage campaign plus an endless seventh stage. Each fixed stage
asks for one more shed than the stage before it: two, three, four, five, six and
seven sheds, which is level 3 through 8. A clear opens a panel over the board
with the cleared title, seven stage
diamonds and a Space prompt. Space then clears the screen: the snake regrows
from its five starting segments at the start cell, the score and best score
carry over, and the orchard gains one more apple tree, so stage N runs with N
trees. The seventh stage never clears and keeps levelling forever.

Skins follow the stage rather than the level. Stages one to six use the first
six skins, and the endless stage keeps the full-spectrum crystal skin. Levelling
there shows up as a wider, brighter halo and a faster spectrum flow instead of a
new palette. The header shows the current stage as "Stage" plus its number and
seven diamonds to the right of the wordmark.

The last fixed stage needs seven sheds and ends with a 24-segment snake, about
110 apples, and the whole campaign costs about 340 apples. The endless stage has
no ceiling, so the halo width caps at 5.5 cells and the flow at six times the
base rate.

## Autosave and rewind

Existing 33 by 16 boards and undo records load with an empty seventeenth
row at the bottom. Each record is verified with its original checksum
before conversion. New writes use the expanded board layout.

The game loads progress from `%LOCALAPPDATA%\PureGpuSnakeResLang\progress.mdb` on
launch. Each move, pause, safety change, reset and undo updates the file.
Loading clears held input and transient effects and preserves the saved
safety setting. Active and paused games open with the pause panel visible.
Ready and finished rounds keep their respective prompts. Use Restart game in the pause menu to reset a round.

Backspace, E or Q restores the previous board, score, growth, shell timers, tree
and random seed. The best score and current safety setting survive undo.
The Rewind counter (Steps left) in the footer starts at zero and grows with each successful move up to
1,000. Moving after rewinding starts a new branch. Reset and retry clear the
history. A lost game can be rewound before retrying.

LMDB stores the board and the bounded rewind history in one write transaction
per change. It uses copy-on-write pages, alternating metadata pages and
the default synchronous commit settings. The game reads both application
checkpoints from one snapshot and verifies checksums on the chosen board
and its entire history. If the newest checkpoint fails validation, it
tries the preceding one. A stale second instance cannot commit over another
game's newer transaction.

Saves from earlier layouts are upgraded on load: version `0x534e0001` boards
(33x16 cells, no skin links) and version `0x534e0002` boards (one tree centre
instead of the stage block) are converted into the current record. The older
layout has no stage, so the board, score and length are kept while the run
restarts at the first stage goal; without that clamp a long run would clear
every fixed stage in a row. If neither
checkpoint can be read at all, the game moves the file aside as
`progress.mdb.unreadable-<timestamp>`, keeps its bytes for inspection and
starts a fresh session, so a damaged or future save never leaves the game
stuck on Save failed.

When the new database is empty, the game imports a valid legacy
`progress.bin` and its rewind history in one transaction. The old file stays
intact. An unreadable legacy file is set aside the same way. The adjacent
`progress.mdb-lock` is managed by LMDB. Close the game before copying the
database for backup. Smoke tests use disposable databases and simulate
aborted transactions, damaged records and version upgrades.

## Snake evolution

Each shed raises the displayed level by one. The level is the saved shed
count plus one. Rewinding restores the corresponding appearance. Levels
do not affect points, movement, shedding thresholds or collision rules.

The stage picks the skin, so a new stage is a new look. Stages one to six use
pearl white, emerald green, ice blue, violet, orange and crimson in order. The
endless stage keeps the full-spectrum look: the whole body and halo cycle
through the spectrum, with a pearl head, a forehead jewel and matching colors
on the level label and popup. The spectrum repeats every 14 cells along the
body, including bends.

The stage skin ignores the level, so shedding inside one stage keeps the
palette and only sends a light band from tail to head. In the endless stage the
level instead drives the halo. Level 1 starts at a width of one cell and a 10%
gain; each level adds a quarter cell and one point of gain, and the width caps
at 5.5 cells. From level 10 the flow also speeds up one step per level, up to
six times the base rate. The renderer triples the area outside the body for the
base width, accounting for the straight sides and rounded ends. Nearby
turns share one halo and the board clips it at the edges.
The two saved settings multiply the flow speed and brightness independently.
The animation runs independently of movement and
continues during pause. The settings file stores `Display/PrismSpeedPercent`
and `Display/SnakeGlowPercent` separately from movement speed and apple glow.

A light band sweeps from tail to head over 800 ms after each shed.
The popup follows the head, and the shed cue rises a semitone per level
through level 10. Neither effect interrupts movement.

## Apples and shedding

The snake starts at length 7 with one white apple and one solid 3x3 apple
tree. Each stage runs with as many trees as its number, one on the first stage
and seven from the seventh on. Each new round randomly places every tree with
two clear rings between its footprint and the board edges, starting snake and
route to the first apple, and keeps trunks at least five cells apart, so two
cells stay open between neighbouring 3x3 footprints. If a crowded board cannot
honour the wide gap, the draw relaxes it one cell at a time instead of dropping
a tree. Hitting any of their nine cells ends the round.

| Apple | White | Green | Blue | Purple | Orange | Red |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Points | 1 | 2 | 4 | 8 | 16 | 32 |

Every five successful moves each tree checks its own neighbourhood and stocks
itself, so the orchard no longer shares one rotating turn. A tree that has no
red apple within the two surrounding rings chooses a random eligible cell
there, diagonals included. It drops a white apple on empty ground, turns
either kind of shed skin into a green apple, or upgrades an existing apple by
one level up to red. A tree that already holds a red apple skips the period,
and a tree whose whole ring is blocked waits for the next one. Every tree is
evaluated in the same move, so two barren trees refill together.

Each apple grows the snake by one segment. Its point value rises from the
pickup in the matching color and fades over 720 ms. The GPU tracks the
last 24 pickups independently, including pickups on consecutive frames.
Eating any apple or edible skin triggers one random placement on the board.
Every third white apple grants a second placement. Each placement creates
a white apple on empty ground, turns solid skin into a green apple, or
upgrades an existing apple by one level, capped at red. An upgrade leaves
the apple count unchanged. Placements never carry over to later moves.

The run starts with five segments. The first shed occurs at length 10, so the
following sheds occur at 12, 14, 16 and so on. LENGTH shows
the current length and the next threshold. The leading five segments stay
alive, including the head. The remaining segments form a shell with a torn
edge. All new segments are protected from placement on the shedding move,
including tree drops. The charcoal shell has sulfur-yellow spots and
skulls. Touching
an intact segment ends the game. Surviving segments stay solid for 20 successful
movements. Starting with movement 21, one segment per movement rots from
its tail end and turns into edible pearl-white scales. Paused frames and animation
time do not advance decay. Different shells decay independently.

Eating a rotten segment gives the same floating white `+1` as a white apple,
grows the snake by one segment and can trigger another shed. It does not advance the white apple bonus. Rotten
segments remain until eaten or converted by the tree. The header shows level, length, the next shedding threshold, score and best score. Reset and retry clear all shells
and restore one apple while preserving the session best.

## Music and sound effects

[src/music.cpp](src/music.cpp) defines 24 original stereo loops. Each score
has an eight-bar melody and chord sequence followed by an eight-bar reprise
with extra harmonies and accompaniment. Each launch starts at a
random track. Each track plays three times in full before the next one starts.
Read down each column in order. Track 24 leads back to track 1.

| Style | Tracks 1-8 | Tracks 9-16 | Tracks 17-24 |
| --- | --- | --- | --- |
| Forest | Orchard | Rain Canopy | Twig Dance |
| Cafe | Corner Table | Last Train | Velvet Booth |
| Moon | Pearl Lake | Fireflies | Silver Reeds |
| Coast | Sandbar | Sailing Home | Lagoon |
| Garden | Petal Path | Morning Dew | Wild Roses |
| Neon | Night Tram | Crosswalk | Afterglow |
| Sprint | Ridgeline | Slipstream | Summit |
| Space | Blue Orbit | Pale Rings | Event Horizon |

Each arrangement selects its own instruments, drum pattern, bass rhythm,
swing and stereo delay. Each worker caches notes by instrument and pitch
within one track. Note tails wrap around the loop and the two channels fade
to zero at the endpoints. The full PCM music bank occupies about 155 MiB.

[src/audio.cpp](src/audio.cpp) queues the playlist on one XAudio2 voice.
Each buffer repeats twice after its initial play. The buffer completion
callback returns it to the end of the queue. Transitions follow the audio
cursor, including while the window is minimized. Level changes, rewinding,
restarting, pausing gameplay and changing game speed leave the playlist alone.

A successful Rewind plays a centered descending sweep. Each additional
step while held plays a quieter 44 ms pulse. Empty history stays silent.
Both sounds use the Effects volume slider and the shared mute setting.

Seventeen short retro effects cover start/retry, quiet movement ticks, executed
turns, eating apples, the extra-apple bonus, shedding, the first rotten
segment of each shell, pause, resume, reset, collision and safety blocks.
Eating edible skin plays exactly the white apple pickup melody.
Idle frames and rejected reversals stay silent. Each apple tier has its own
melody. White starts with two notes, and higher tiers use quicker attacks,
higher pitches and longer flourishes. Red ends on a high C. Pickup melodies
continue to play alongside a simultaneous bonus or shed. A shed takes
priority over the bonus cue when both trigger together.

XAudio2 plays stereo music and mono effects at 48 kHz with 16-bit PCM.
All samples are synthesized at startup without external audio files. Attack and release envelopes soften
the tones, and movement ticks use a lower volume than milestone effects.
If no audio output is available, the game continues without sound.

Music synthesis starts before window creation and overlaps controller, GPU
and audio device setup. The game uses one fewer worker than the reported
logical processor count, with a minimum of one. Workers claim independent
tracks and write separate PCM buffers. The main thread joins them before
submitting music to XAudio2.

Effects route through a stereo submix with equal-power panning. The leftmost
board column maps to -1, the center to 0 and the rightmost to +1, using
`pan = 2 * column / (COLS - 1) - 1`. Movement, turns, eating and shedding
capture the new head position; collisions use the impact column. Skin decay
uses the decaying segment's position. Each event keeps its own position even
when later frames move the snake again. Music uses its own stereo mix.
`Audio::play(events, pan)` also accepts an explicit floating-point pan, clamps
it to [-1, 1] and centers non-finite values. `Audio::play(SoundEvents)` accepts
an independent pan for each event. Reused voices receive a fresh pan before
each effect starts.

The Effects volume slider changes an effects submix; Music volume changes the looping music
voice. Neither changes the other channel or the system volume. Zero effect
volume stops new effects from being queued; zero music volume silences the
loop while its playback position keeps advancing. The **M** toggle stops
active effects and pauses the music cursor while retaining both chosen
volumes. Unmuting resumes the same music position and plays only new effect
events. The mute setting is stored as `Audio/Muted` in the same
`%LOCALAPPDATA%\PureGpuSnakeResLang\settings.ini` file as the display settings;
starting the game does not create or rewrite the file.

The GPU emits a fresh 32-bit sound event mask and thirteen emitting columns
each dispatch. Each apple tier uses a separate event bit. At most one
apple can be eaten per dispatch. Blue through red share the white pickup
column, and green uses the former skin column to preserve the save layout. Two readback buffers accompany the existing back-buffer slots.
The CPU polls completed copies and drains a slot before reusing it. Repeated event types are coalesced using
their latest emitting position, ordered by submission fence value. The
standalone benchmark leaves this event readback disabled.

The smoke test checks all nineteen effect waveforms, all 384 music bars,
stereo separation, peak levels and loop endpoints. Short excerpts exercise
a full rotation, three plays per track, wraparound, independent channel
gains and mute/resume while the mastering
voice stays fixed at zero volume. Runs under `run_silent.py` also force
zero output volume, since an isolated desktop shares the system audio
endpoint. These checks never play through the speakers or change system
volume. Stereo tests check left, center and right routing, equal power,
independent effect positions and voice reuse. GPU tests check event timing,
asynchronous position delivery and position retention across frames. The
display test checks the Sound menu action and saved preference.

## Capture an image

For an HDR capture, check for **HDR On** in the pause panel. Place the pointer
inside the game and press **P**. Keep the pointer there until
**Copied** appears in the footer. **Copy failed** indicates a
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
by a local timestamp with milliseconds, for example `labs_pure_gpu_snake_res_lang_joy_spine_20261215-192548-860.jxr`.
A numeric suffix prevents overwriting an existing capture. Open the file in
HDR + WCG Image Viewer. The footer shows **JXR saved**, **PNG saved** or
**Save failed** alongside the clipboard result.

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
windowProc -> play -> Frame (31 x 32 bits) -> root constants at b0
                                             |
                       Dispatch(1, 1, 1) -> Simulate
                                             | write via u0 and u1 (UAV)
                                         Header and grid in GPU memory
                                             | transition UAV -> pixel SRV
                       Dispatch          -> Animate evaluates live Spine poses
                       DrawIndexedInstanced -> GrassVS and GrassPS fill foliage color and root depth
                       DrawInstanced(3)  -> DrawGame reads t0 through t10
                                             |
                                      back buffer -> Present -> fence
```

1. **Input.** [src/main.cpp](src/main.cpp) sends a direction, action bits,
   elapsed milliseconds, a seed, a visual clock, fullscreen dimensions,
   VSync, scene brightness, apple glow radius and brightness offsets, capture status, FPS, mute status,
   effect volume, music volume, speed, hover, save status, the held direction, language, pause view, prism speed, snake glow and prism phase. The GPU submission
   code fills in the active HDR status.
   The shader accumulates
   time between frames.
   Each frame contributes at most 50 ms of real time. The shader multiplies
   that delta by the slider setting and the stage pace and accumulates
   simulation time in hundredths of a millisecond, preserving fractional time
   even at 0.10x.
   At the 300% ceiling a capped 50 ms frame advances the clock by 150 ms, so
   each frame needs at most one movement tick. Sprite animation uses the
   independent
   visual clock.
2. **Binding.** `Gpu::createState` creates one buffer with a 2,672-byte saved prefix. The 428-byte
   header and the 561 tagged cells each have a UAV and a matching SRV.
   The grid views also cover 561 temporary lists of 82 words after the
   prefix. Only the prefix participates in readback, undo and autosave.
   `Gpu::createPipelines` declares one descriptor table with a two-descriptor
   UAV range and an eleven-descriptor SRV range. Bind the heap, set the root
   signature, then bind the table for each stage. The compute shader uses
   `u0` and `u1`. The pixel shader reads `t0` through `t10`. The compute and
   graphics stages each need their own root bindings.
3. **Simulation.** [shaders/simulate.hlsl](shaders/simulate.hlsl) launches
   one group of 561 threads. Each thread owns the cell whose index is
   `y * 33 + x`. Thread zero decides the next move. All threads update their
   cells from a shared snapshot. See the example below.
4. **Drawing.** A resource transition makes the compute writes visible to
   the pixel shader. In [shaders/render.hlsl](shaders/render.hlsl),
   `Fullscreen` derives three vertices from `SV_VertexID`. `DrawGame` uses
   pixel coordinates to find a cell, draw its shape and connect consecutive
   ages. The score uses the same GPU state and the runtime glyph atlas. In fullscreen, the shader centers the
   1280 x 800 canvas and scales both axes equally to keep the cells square.
5. **Presentation.** The texture returns to `PRESENT`. The game buffer decays
   to `COMMON` after the command batch completes and promotes to UAV on its
   next compute access. A fence signaled after `Present` protects allocator
   reuse and final shutdown. Each back buffer has its own allocator.
6. **Sound and progress.** After drawing, copy the game state into the
   current slot. Completed states are consumed in fence order. The CPU maps
   the sound columns to stereo pan values and writes progress changes to
   disk. Undo and exit drain outstanding submissions first.

## Trace the first apple

Hold Right in manual mode. The head starts at `(16, 7)` and the
apple at `(21, 7)`. After the first step and four 150 ms ticks, the score becomes 1, the length
becomes 11 and the next tick still takes 150 ms. On the tick that completes five
moves, every tree without a ripe apple refills its own ring, while the eaten
apple is also replaced somewhere on the board.

Each live cell stores its remaining lifetime in ticks. Consider a three-segment
snake moving right. The two outcomes below start from the same four cells.

| Situation | Tail side | Middle | Old head | Destination |
| --- | ---: | ---: | ---: | ---: |
| Before | 1 | 2 | 3 | 0 |
| Ordinary move | 0 | 1 | 2 | 3 |
| Eating an apple | 1 | 2 | 3 | 4 |

On an ordinary move the old tail vacates its cell. This is why `Decide`
rejects live ages above 1. On growth, every live cell keeps its age.
Each eligible cell proposes a hash with its index in the low ten bits.
`InterlockedMin` picks one proposal per placement. The pending trees resolve
first, one fruit each, followed by the replacement and any bonus. A placement
with no candidates expires immediately.

The upper three bits of a cell distinguish trees, apples, solid skin and rotten
skin from live ages. The low three bits of each apple store its level from 0 to 5.
Skin stores age in bits 0..9, original neighbor directions in bits 10..13, its
decay countdown in bits 14..23, and a shell ID in bits 24..28. Shedding remaps
the leading live ages to 1..10 and tags the trailing cells as skin. Solid skin
counts down once per movement, including moves that eat food. A countdown
of one becomes edible on the upcoming move, before collision is decided.
Rendering connects consecutive ages only within the same live snake or shell.
A missing original neighbor exposes a torn edge. Even isolated pieces keep
their original orientation and bends.

Three different synchronization mechanisms appear in this example.

| Mechanism | What it guarantees |
| --- | --- |
| `GroupMemoryBarrierWithGroupSync` | All threads in the group finish a shared-memory phase before the next begins. Even paused threads must reach each barrier. |
| UAV to pixel SRV transition | The draw can read the writes from this dispatch on the same command queue. |
| Queue fence | The CPU can safely reuse a command allocator or inspect completed test copies. |

For a larger board, check two independent limits. A structured element
can occupy at most 2,048 bytes. Separate views keep the header stride at
428 bytes and the grid stride at 4 bytes. A group can contain at most 1,024 threads. To synchronize
multiple groups, split the phases into dispatches with resource barriers.

## Verify the GPU output

Run the smoke test on a private desktop and export PNG previews with Pillow.
Each filename includes the first 16 hex digits of the final PNG's SHA-256 hash.
The script prints the paths to share. Use --exe for another build.

```powershell
python labs/pure_gpu_snake_res_lang_joy_spine/tools/screenshots.py
```

[src/smoke.cpp](src/smoke.cpp) checks animation, event timing and scene exposure and apple halo size in SDR and, when
available, HDR. It verifies the HDR PNG encoder with known FP16 samples.
[src/smoke_window.cpp](src/smoke_window.cpp) exercises slider callbacks in windowed and fullscreen modes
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
sixth and ninth white apple bonuses, the 10-to-5 shed, the 20-movement delay,
gradual decay, solid and edible collisions, repeated sheds, pause, reset and
apple placement on a full board. The tests also exercise safety blocks, progressive shedding, autosave recovery and the 1,000-step history boundary.
Speed tests cover the slider's 0.10x to 2.00x range, the stage pace multiplier,
submillisecond accumulation,
fixed intervals after eating, manual turns, pause, collision and shedding at the
300% pace ceiling.
The display tests exercise the footer, pause panel and all four sliders, including exact setting reloads,
limits, unchanged thumb clicks, delayed saving and dragging across other tracks. They also
check that the retired foliage rows respond to neither clicks nor keys and that stale
foliage settings keys stay ignored.
The two audio tracks also verify that adjusting music preserves the effect volume.
The optional `--capture` flag writes `ready.ppm`, `playing.ppm`, `paused.ppm`,
`lost.ppm`, `glow-off.ppm`, `glow-max.ppm`, `levels.ppm`, `points.ppm`, `apples.ppm`, `shed.ppm`, `torn.ppm` and `rotten.ppm` in the launcher's working
directory beside the executable. The test enables the D3D12 debug layer
when available.

The halo regression scene captures the unevenly spaced white apples,
the mixed cluster and a shell near apples. With `--smoke --capture`,
`halo-scene.ppm` holds the SDR render and `halo-hdr-preview.png` holds
the tone-mapped HDR render when available. Tests compare a three-way
junction with two nearby samples in the original back buffer.

## Smooth halo GPU comparison

Both Release builds used the same `--benchmark-glow` scenes on an AMD
Radeon RX 9070. The baseline selected the largest halo contribution per
pixel. The new version blends the contributions and compresses their
combined energy. The play scene uses the opening board. The apple scene
contains all six tiers, the light scene includes a level 50 snake by the
tree, and mixed includes a 90-segment level 50 coil, 88 edible segments
and 104 apples.

Six paired runs alternated launch order. Each case discarded 256 warmup
frames and measured 768 frames per run. The numbers are medians of the
six per-run medians and P95s in microseconds. D3D12 timestamps include
simulation and rendering and exclude Present. Short frame timings are
sensitive to GPU clock variation.

| Scene | Mode | Resolution | Before | Smooth | Change | Before P95 | Smooth P95 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| play | HDR | 1280x800 | 45.58 | 46.34 | +1.7% | 49.92 | 50.26 |
| mixed | HDR | 1280x800 | 157.38 | 170.58 | +8.4% | 163.68 | 177.32 |
| light | HDR | 1280x800 | 62.58 | 64.84 | +3.6% | 63.42 | 65.72 |
| apple | HDR | 1280x800 | 54.10 | 55.38 | +2.4% | 54.50 | 55.78 |
| play | HDR | 3840x2160 | 251.38 | 253.58 | +0.9% | 272.98 | 274.06 |
| mixed | HDR | 3840x2160 | 602.04 | 613.48 | +1.9% | 762.44 | 746.94 |
| light | HDR | 3840x2160 | 190.26 | 190.98 | +0.4% | 202.24 | 194.78 |
| apple | HDR | 3840x2160 | 170.38 | 165.32 | -3.0% | 187.98 | 171.60 |
| play | SDR | 1280x800 | 36.00 | 31.60 | -12.2% | 39.96 | 34.46 |
| mixed | SDR | 1280x800 | 123.54 | 119.38 | -3.4% | 128.98 | 126.12 |
| light | SDR | 1280x800 | 55.34 | 54.26 | -2.0% | 57.20 | 57.52 |
| apple | SDR | 1280x800 | 54.18 | 54.26 | +0.1% | 56.12 | 56.10 |
| play | SDR | 3840x2160 | 250.44 | 270.98 | +8.2% | 272.30 | 288.28 |
| mixed | SDR | 3840x2160 | 552.82 | 623.36 | +12.8% | 632.24 | 738.52 |
| light | SDR | 3840x2160 | 199.98 | 216.72 | +8.4% | 203.46 | 222.88 |
| apple | SDR | 3840x2160 | 176.14 | 184.22 | +4.6% | 179.66 | 187.68 |

## Apple lighting GPU comparison

The Release `--benchmark-glow` run adds the apple scene with six tiers
beside a live snake, a row of edible skin and a tree. Both builds used
the same harness, the previous distance fields and the prism lighting.
The other three scenes are described below. Six paired runs alternated
launch order on the Radeon RX 9070. Each case timed 768 frames after
256 warmup frames per run. D3D12 timestamps cover simulation through
drawing and exclude Present. The entries are medians across runs in
microseconds. Launch-to-launch variation is particularly large for
short SDR frames, so small differences can be noise.

| Scene | Mode | Resolution | Before | With apple light | Change | Before P95 | With apple light P95 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| play | HDR | 1280x800 | 44.74 | 45.14 | +0.9% | 48.92 | 49.26 |
| mixed | HDR | 1280x800 | 145.94 | 153.96 | +5.5% | 151.16 | 161.02 |
| light | HDR | 1280x800 | 61.46 | 61.92 | +0.7% | 62.20 | 63.06 |
| apple | HDR | 1280x800 | 52.24 | 53.82 | +3.0% | 52.62 | 54.24 |
| play | HDR | 3840x2160 | 241.90 | 248.68 | +2.8% | 263.58 | 268.76 |
| mixed | HDR | 3840x2160 | 536.34 | 609.34 | +13.6% | 645.76 | 732.92 |
| light | HDR | 3840x2160 | 181.82 | 189.68 | +4.3% | 186.40 | 197.08 |
| apple | HDR | 3840x2160 | 151.48 | 167.40 | +10.5% | 154.10 | 173.16 |
| play | SDR | 1280x800 | 28.30 | 32.24 | +13.9% | 30.98 | 35.52 |
| mixed | SDR | 1280x800 | 97.36 | 113.76 | +16.8% | 100.72 | 118.96 |
| light | SDR | 1280x800 | 46.44 | 51.62 | +11.2% | 48.24 | 54.64 |
| apple | SDR | 1280x800 | 44.58 | 50.84 | +14.0% | 46.58 | 54.04 |
| play | SDR | 3840x2160 | 213.58 | 250.66 | +17.4% | 230.16 | 273.00 |
| mixed | SDR | 3840x2160 | 524.26 | 569.16 | +8.6% | 561.96 | 670.76 |
| light | SDR | 3840x2160 | 202.90 | 199.52 | -1.7% | 208.82 | 204.48 |
| apple | SDR | 3840x2160 | 169.14 | 172.68 | +2.1% | 172.30 | 176.98 |

## Reflected light GPU comparison

The Release `--benchmark-glow` replay includes three scenes. The play
case starts at level 1, where the effect is inactive. The mixed case uses
the folded level 50 snake described below. The light case places a
16-segment level 50 snake beside a tree, ten edible segments and one red
apple. Both level 50 scenes use the same animated phase in both builds.

On the RX 9070, six pairs alternated launch order using the same scene
fixtures and distance fields. Each run discarded two 128-frame warmups,
then timed 768 frames per case with D3D12 timestamps, excluding Present.
The table gives medians of per-run medians and P95s in microseconds.
The SDR timings fluctuate between launches, especially at 1280 x 800.
Lower medians in those cases do not establish a speedup.

| Scene | Mode | Resolution | Before | With light | Change | Before P95 | With light P95 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| play | HDR | 1280x800 | 42.82 | 44.70 | +4.4% | 47.06 | 48.94 |
| mixed | HDR | 1280x800 | 135.58 | 146.20 | +7.8% | 140.42 | 151.44 |
| light | HDR | 1280x800 | 51.32 | 61.64 | +20.1% | 52.14 | 62.48 |
| play | HDR | 3840x2160 | 228.26 | 227.74 | -0.2% | 251.28 | 249.90 |
| mixed | HDR | 3840x2160 | 521.84 | 523.54 | +0.3% | 613.34 | 615.34 |
| light | HDR | 3840x2160 | 164.94 | 181.12 | +9.8% | 169.36 | 185.06 |
| play | SDR | 1280x800 | 32.44 | 28.82 | -11.2% | 36.20 | 31.72 |
| mixed | SDR | 1280x800 | 109.94 | 99.00 | -10.0% | 115.56 | 104.40 |
| light | SDR | 1280x800 | 49.14 | 49.88 | +1.5% | 50.64 | 52.74 |
| play | SDR | 3840x2160 | 235.34 | 224.34 | -4.7% | 252.92 | 240.86 |
| mixed | SDR | 3840x2160 | 489.84 | 513.62 | +4.9% | 569.12 | 587.38 |
| light | SDR | 3840x2160 | 168.70 | 190.60 | +13.0% | 173.02 | 194.74 |

## Distance field GPU comparison

Run the Release build on an isolated desktop from the repository root.

```powershell
python tests/phys/run_silent.py --exe build/snake-joy-spine/Release/labs_pure_gpu_snake_res_lang_joy_spine.exe --log build/snake-joy-spine/glow.log --timeout 90 -- --benchmark-glow
```

On 2026-12-16 the same harness ran on an AMD Radeon RX 9070 with the
previous center-based halos and the new distance fields. Five paired
runs alternated launch order. Each case discarded two warmup batches
then recorded six batches of 128 frames per run. Values below are the
medians of the five per-run medians and P95s, in microseconds. Timestamps
cover simulation, emitter binning where present, transitions and drawing.
They exclude startup atlas generation, CPU work and Present.

The play replay uses seed 1234, 8 ms steps and held right input. The mixed
fixture holds a folded 90-segment level 50 snake, 88 edible segments and
104 apples across all tiers, with a 24 ms animation step. Both use default
glow controls. GPU clocks and other workloads can affect absolute results.

| Scene | Mode | Resolution | Old median | SDF median | Change | Old P95 | SDF P95 |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| play | HDR | 1280x800 | 90.68 | 47.12 | -48.0% | 95.04 | 51.76 |
| mixed | HDR | 1280x800 | 203.32 | 135.76 | -33.2% | 219.36 | 150.40 |
| play | HDR | 3840x2160 | 412.84 | 228.12 | -44.7% | 469.04 | 249.72 |
| mixed | HDR | 3840x2160 | 728.88 | 496.84 | -31.8% | 774.60 | 594.80 |
| play | SDR | 1280x800 | 45.64 | 30.60 | -33.0% | 47.44 | 34.40 |
| mixed | SDR | 1280x800 | 114.04 | 101.36 | -11.1% | 116.28 | 106.56 |
| play | SDR | 3840x2160 | 303.48 | 213.96 | -29.5% | 332.80 | 228.64 |
| mixed | SDR | 3840x2160 | 714.40 | 494.56 | -30.8% | 725.44 | 562.12 |

The distance atlas and per-cell lists add about 7.21 MiB of GPU storage
before allocation alignment. Saves and per-frame readbacks keep the same size.

## Reproduce the GPU comparison

Build the resource version above. Configure a second build with
`SNAKE_RES_BASELINE=ON` to use the original sibling lab's unmodified HLSL
and shared game layout with the same D3D12 submission and query code.
That build only runs the benchmark. Use these commands from the repository root.

```powershell
cmake -S labs/pure_gpu_snake_res_lang_joy_spine -B build/snake-joy-spine-base -DSNAKE_RES_BASELINE=ON
cmake --build build/snake-joy-spine-base --config Release --target labs_pure_gpu_snake_res_lang_joy_spine
python tests/phys/run_silent.py --exe build/snake-joy-spine-base/Release/labs_pure_gpu_snake_res_lang_joy_spine_baseline.exe --log build/snake-joy-spine-base/bench.log --timeout 45 -- --benchmark
python tests/phys/run_silent.py --exe build/snake-joy-spine/Release/labs_pure_gpu_snake_res_lang_joy_spine.exe --log build/snake-joy-spine/bench.log --timeout 45 -- --benchmark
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
