Run after building the `examples_joypad` target, on an unlocked Windows desktop:

```powershell
python tests/joypad/keymap_editor_smoke.py --minimum 1024 640
```

The script checks scene navigation, text dragging, all four controls of a
three-segment connector, Chinese text editing, automatic saving, and identical
display after restarting the app. It also captures the default layout at
1280×800 and 1024×640, both editor modes, and the saved display.

Input messages target only the test application's HWND. The script does not
inject global mouse or keyboard input and does not change the clipboard. It
temporarily activates the application for screenshots and restores the prior
foreground window afterward. Layout files and captures go under
`cmake-build-debug/keymap-editor-smoke`; the user's layout is never opened.

Use `--exe` or `--artifacts` to override the executable or output directory.
