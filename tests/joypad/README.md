Run after building the `examples_joypad` target, on an unlocked Windows desktop:

```powershell
python tests/joypad/keymap_editor_smoke.py --minimum 1024 640
```

The script checks scene navigation, text dragging, all three controls of a
two-segment connector, Chinese text editing, automatic saving, line width limits,
and the color dialog's live preview, Cancel, Escape, alpha selection and confirmation.
Pixels at low, middle and high saturation must match the preview swatch.
Modal input must leave descriptions unchanged; Cancel must restore the panel's
pixels exactly with no leftover picker label. Saved line styles and the display must match
after restarting the app; a version 3 fixture also verifies migration to version 4.
It captures the default layout and color dialog at 1280×800 and 1024×640, both
editor modes, and the saved display.

Input messages target only the test application's HWND. The script does not
inject global mouse or keyboard input and does not change the clipboard. It
temporarily activates the application for screenshots and restores the prior
foreground window afterward. Layout files and captures go under
`cmake-build-debug/keymap-editor-smoke`; the user's layout is never opened.

Use `--exe` or `--artifacts` to override the executable or output directory.

To check the compiled default coordinates and empty callouts, run:

```powershell
python tests/joypad/keymap_visibility_smoke.py
```

This checks that clearing an input (including spaces) hides its connector and
controls, prevents hidden dragging, and survives a restart. Refilling the input
must restore the connector with its saved geometry. It uses a separate layout
fixture and captures under `cmake-build-debug/keymap-visibility-smoke`.
