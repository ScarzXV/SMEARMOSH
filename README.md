# SMEARMOSH v0.8.0
ASCII, dither and datamosh editor for photos, videos and cameras. Developed by **ScarzXV**.
C++17 · OpenGL 3.3 (GLFW + GLAD + Dear ImGui) · FFmpeg · CPU fallback.

**[Download the Windows installer](https://github.com/ScarzXV/SMEARMOSH/releases/latest)**

## Build (Windows, MSYS2 UCRT64)
    bash /c/Users/andre/source/smearmosh/build_msys2.sh
Installs packages if needed, builds `build/smearmosh.exe`, copies its DLLs, and commits a git snapshot.
Quick rebuild after small changes: `cd /c/Users/andre/source/smearmosh && cmake --build build`

Undo to a previous version: `git log --oneline` then `git checkout <id> -- .` and rebuild.

## Release build on your own PC (optional)
    bash /c/Users/andre/source/smearmosh/package_release.sh
Builds against an **LGPL** FFmpeg (downloaded once into `third_party/ffmpeg-lgpl`) instead of MSYS2's
GPL one, and writes `dist/SMEARMOSH-v<ver>-setup.exe`, `...-win64.zip` and `SHA256SUMS.txt`.
`dist/symbols/*.map` turns a user's `crash.log` back into function names - keep it, don't ship it.

## Publishing an update
1. Raise the version in `src/common.h` (`kAppVersion`), `CMakeLists.txt` (`project(... VERSION)`) and `assets/smearmosh.rc`.
2. Write the patch notes in `release/notes/v<version>.md`. They show up in the app too.
3. Commit and push to `main`.

GitHub then builds the installer on Windows, installs and starts it as a test, and publishes the release
(`.github/workflows/release.yml`, about 15 minutes, progress in the Actions tab). Nothing is published if a test fails.
Users get it from Menu -> Check for updates. The download is refused if its checksum doesn't match.

## Using it
- **Open file...** (Ctrl+O) or drag & drop. **Camera** uses the input camera picked in Settings.
- **STYLE**: ASCII and Dither are independent switches (both on = ASCII over dither, both off = effects only).
  10 character sets + custom, 7 dither patterns, dot size, tones, mono/source color, hue-wheel + hex colors.
- **EFFECTS**: brightness, contrast, gamma, saturation, hue shift, luminance range, threshold, blur,
  sharpen, glow, glow radius, sparkle, pulse (BPM), stutter, glitch, noise. Right-click any slider to reset.
- **OUTPUT**: resolution, aspect, fit/fill, virtual camera, record preview, export.
- **SETTINGS**: export folder, input camera, virtual camera name, VSync, CPU renderer.
- **MEDIA / TIMED FX**: drag files and effect blocks onto the timeline. Blocks: Melt, Bloom, Motion smear,
  Block glitch, plus every look and motion effect. Trim, fade and tune each one on the right.
- **Timeline**: layers, main track, sound. CapCut keys (full list in Settings).
- **LYRICS**: right-click a clip with sound -> Auto lyrics. Words, syllables, beat and rhymes are found on the
  PC (whisper.cpp, 574 MB model downloaded once to `%APPDATA%/SMEARMOSH/models`). Fix words in the list,
  drag syllables or tap them in with T, then style them: font swaps, self-writing strokes, living ink, rhyme glow.
- **Menu**: projects (`.smosh`), restore last project, check for updates.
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

## Code map
`project` edit data and rules, `compositor` layers per frame, `mosh` datamosh, `player` clock and threads,
`audio` mixing, `timeline` editor UI, `panels` everything else, `updater` GitHub releases,
`transcribe` song to timed words, `phonetics` syllables and rhymes, `lyrics` caption drawing (`lyric_shade.inl` is
compiled both as GLSL and C++), `lyrics_ui` its tab.
Tests: `cmake --build build --target smearmosh_edittest && build/smearmosh_edittest some-video.mp4`

## Not yet
- macOS build / virtual camera.

## Credits
Virtual camera source structure based on VCamSample by Simon Mourier (MIT).
JetBrains Mono font, SIL Open Font License 1.1 (`third_party/fonts/OFL.txt`). stb_image / stb_image_write (public domain). miniaudio (public domain / MIT-0).
