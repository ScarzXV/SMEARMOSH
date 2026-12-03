# SMEARMOSH v0.2.0
Live ASCII / dither art from photos, videos and cameras. Developed by **ScarzXV**.
C++17 · OpenGL 3.3 (GLFW + GLAD + Dear ImGui) · FFmpeg · CPU fallback.

## Build (Windows, MSYS2 UCRT64)
    bash /c/Users/andre/source/smearmosh/build_msys2.sh
Installs packages if needed, builds `build/smearmosh.exe`, copies its DLLs, and commits a git snapshot.
Quick rebuild after small changes: `cd /c/Users/andre/source/smearmosh && cmake --build build`

Undo to a previous version: `git log --oneline` then `git checkout <id> -- .` and rebuild.

## Using it
- **Open file...** (Ctrl+O) or drag & drop. **Camera** uses the input camera picked in Settings.
- **STYLE**: ASCII and Dither are independent switches (both on = ASCII over dither, both off = effects only).
  10 character sets + custom, 7 dither patterns, dot size, tones, mono/source color, hue-wheel + hex colors.
- **EFFECTS**: brightness, contrast, gamma, saturation, hue shift, luminance range, threshold, blur,
  sharpen, glow, glow radius, sparkle, pulse (BPM), stutter, glitch, noise. Right-click any slider to reset.
- **OUTPUT**: resolution, aspect, fit/fill, virtual camera, record preview, export.
- **SETTINGS**: export folder, input camera, virtual camera name, VSync, CPU renderer.
- Preview: drag to move, wheel or bottom-right slider to zoom, double-click / F to fit. Space pauses video.
- Save PNG (Ctrl+S), Record (Ctrl+R) and Export write to the export folder.

## Pipeline
`source -> A tone/hue/levels/glitch/noise -> B blur/sharpen -> C dither + ASCII -> D glow/sparkle`
GPU: four fragment-shader passes (`renderer_gpu.cpp`). CPU: same stages (`renderer_cpu.cpp`).

## Not yet
- Windows / macOS virtual camera backend (Linux v4l2loopback works). The name setting is already wired.
- Audio in exports.

## Credits
JetBrains Mono font, SIL Open Font License 1.1 (`third_party/fonts/OFL.txt`). stb_image / stb_image_write (public domain).
