# SMEARMOSH v0.9.0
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
(`.github/workflows/release.yml`, about 5 minutes, progress in the Actions tab). Nothing is published if a test fails.
Users get it from the logo menu > Check for updates. The download is refused if its checksum doesn't match.

## Using it
- **Left side, things you add**: Media (import, camera), Blocks (Melt, Bloom, Motion smear, Block glitch and every
  look or motion effect for part of the video), Lyrics (words and captions). Click the lit icon again to fold the panel away.
- **Right side, things you adjust**: Look (ASCII, dither, canvas, presets), Effects (full time), Lyrics (caption look)
  and Clip (whatever is picked on the timeline). Right-click any slider to reset it. A slider turns the accent color once changed.
- **Top bar**: click the logo for projects and updates. Snapshot (Ctrl+S), Record (Ctrl+Shift+R), Clip (Ctrl+K),
  Camera (camera in, virtual camera out), Export (Ctrl+E: size, format, quality).
- **Timeline**: layers, main track, sound. CapCut keys (Settings > Shortcuts). Drag the gap above it to resize. H hides the side panels.
- **Auto lyrics**: right-click a clip with sound. Words, syllables, beat and rhymes are found on the PC (whisper.cpp,
  574 MB model downloaded once to `%APPDATA%/SMEARMOSH/models`). Fix words in the list, drag syllables or tap them in with T.
- **Themes**: Settings > Themes. Seven ready-made ones, every color, and the glass itself (blur, see-through, brightness,
  corners, glow). Changes are kept as "Yours".
- Preview: drag to move, wheel or bottom-right slider to zoom, double-click / F to fit. Space pauses video.
- Snapshot, Record, Clip and Export write to the export folder.
- **Clip**: the app keeps the last 2 minutes of the preview (encoded, ~100 MB RAM at 720p).
  Hit Clip and pick 5 s to 2 min. Turn it off in Settings > Capture if you don't need it.

## Virtual camera (Windows 11)
1. Camera (top bar) -> **Install virtual camera** (one-time, Windows asks for admin).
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
`audio` mixing, `timeline` editor UI, `panels` top bar and side panels, `settings_ui` settings, export and cameras,
`ui` widgets, `theme` colors, `glass` the blurred art behind the panels, `updater` GitHub releases,
`transcribe` song to timed words, `phonetics` syllables and rhymes, `lyrics` caption drawing (`lyric_shade.inl` is
compiled both as GLSL and C++), `lyrics_ui` its tab.
Tests: `cmake --build build --target smearmosh_edittest && build/smearmosh_edittest some-video.mp4`

## Not yet
- macOS build / virtual camera.

## Credits
Virtual camera source structure based on VCamSample by Simon Mourier (MIT).
Figtree, Syne and JetBrains Mono fonts, SIL Open Font License 1.1 (`third_party/fonts/OFL.txt`). Tabler Icons (MIT). stb_image / stb_image_write (public domain). miniaudio (public domain / MIT-0).
