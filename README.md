# SMEARMOSH v0.3.0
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
- Save PNG (Ctrl+S), Record (Ctrl+R), Clip (Ctrl+K) and Export write to the export folder.
- **Clip**: the app keeps the last 2 minutes of the preview (encoded, ~100 MB RAM at 720p).
  Hit Clip and pick 5 s to 2 min. Turn the buffer off in Settings if you don't need it.

## Virtual camera (Windows 11)
1. Output tab -> Virtual Camera -> **Install virtual camera** (one-time, Windows asks for admin).
   This copies `smearmosh_vcam.dll` to `C:\ProgramData\SMEARMOSH` and registers it.
2. Flip the Virtual Camera switch on. Pick the camera (the name set in Settings) in OBS, Discord, Zoom, a browser...
3. Apps see 1280x720 @ 30 fps; your output is scaled/letterboxed to fit. When SMEARMOSH isn't
   sending, the camera shows a dark "no signal" card.
After rebuilding, use **Reinstall** so the new DLL is copied over. Windows 10 has no virtual camera API.

## Pipeline
`source -> A tone/levels/glitch/noise -> B blur/sharpen -> C dither + ASCII -> D glow/sparkle/hue`
GPU: four fragment-shader passes (`renderer_gpu.cpp`). CPU: same stages (`renderer_cpu.cpp`).

## Not yet
- macOS virtual camera.
- Audio in exports and clips.

## Credits
Virtual camera source structure based on VCamSample by Simon Mourier (MIT).
JetBrains Mono font, SIL Open Font License 1.1 (`third_party/fonts/OFL.txt`). stb_image / stb_image_write (public domain).
