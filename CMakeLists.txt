cmake_minimum_required(VERSION 3.21)
project(SMEARMOSH VERSION 0.9.0 LANGUAGES C CXX)
if(WIN32)
  enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)

# ---- GLFW ------------------------------------------------------------------
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glfw GIT_REPOSITORY https://github.com/glfw/glfw.git GIT_TAG 3.4 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(glfw)

# ---- Dear ImGui -------------------------------------------------------------
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.5 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(imgui)
add_library(imgui_core STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp)
target_include_directories(imgui_core PUBLIC ${imgui_SOURCE_DIR})
add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC imgui_core glfw)

# ---- whisper.cpp (turns songs into lyrics, runs on the CPU) -----------------
# Fixed CPU features instead of "native", so a release build runs on other people's PCs.
set(BUILD_SHARED_LIBS OFF)
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
set(GGML_CCACHE OFF CACHE BOOL "" FORCE)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64|^$")
  foreach(f AVX AVX2 FMA F16C BMI2 SSE42)
    set(GGML_${f} ON CACHE BOOL "" FORCE)
  endforeach()
endif()
FetchContent_Declare(whisper GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git GIT_TAG v1.9.6 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(whisper)

# ---- glad (pre-generated GL 3.3 core) ---------------------------------------
add_library(glad STATIC third_party/glad/src/gl.c)
target_include_directories(glad PUBLIC third_party/glad/include)

# ---- FFmpeg: pkg-config (MSYS2 / Linux / macOS) or vcpkg --------------------
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(FFMPEG QUIET IMPORTED_TARGET libavformat libavcodec libavdevice libavfilter libswscale libswresample libavutil)
endif()
if(NOT FFMPEG_FOUND)
  find_package(FFMPEG REQUIRED)  # vcpkg: ffmpeg[avcodec,avformat,avdevice,avfilter,swscale,swresample]
endif()

# ---- shared core (renderers, glyphs, font) ------------------------------------
add_library(smearmosh_core STATIC
  src/renderer_cpu.cpp src/glyphs.cpp src/embedded_assets.c)
target_include_directories(smearmosh_core PUBLIC src third_party)
target_link_libraries(smearmosh_core PUBLIC imgui_core)

# ---- SMEARMOSH --------------------------------------------------------------
set(APP_SOURCES
  src/main.cpp src/app.cpp src/panels.cpp src/settings_ui.cpp src/timeline.cpp src/ui.cpp src/theme.cpp src/glass.cpp src/embed_ui.c src/project.cpp src/compositor.cpp src/mosh.cpp
  src/player.cpp src/audio.cpp src/media_cache.cpp src/media_source.cpp src/decoder.cpp src/encoder.cpp src/replay.cpp
  src/gif.cpp src/updater.cpp src/phonetics.cpp src/transcribe.cpp src/lyrics.cpp src/lyrics_ui.cpp src/embed_lyrics.c src/renderer_gpu.cpp src/vcam.cpp src/platform.cpp src/image_io.cpp)
if(WIN32)
  list(APPEND APP_SOURCES assets/smearmosh.rc src/vcam_win.cpp)
endif()
add_executable(smearmosh ${APP_SOURCES})
target_link_libraries(smearmosh PRIVATE smearmosh_core glfw glad imgui whisper)
set_source_files_properties(src/embed_lyrics.c PROPERTIES COMPILE_DEFINITIONS SM_LYRIC_ASSETS="${CMAKE_SOURCE_DIR}/assets/lyrics"
  OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/lyrics/cmudict.bin")
set_source_files_properties(src/embed_ui.c PROPERTIES COMPILE_DEFINITIONS SM_UI_ASSETS="${CMAKE_SOURCE_DIR}/assets/ui"
  OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/ui/icons.ttf")
if(TARGET PkgConfig::FFMPEG)
  target_link_libraries(smearmosh PRIVATE PkgConfig::FFMPEG)
else()
  target_include_directories(smearmosh PRIVATE ${FFMPEG_INCLUDE_DIRS})
  target_link_libraries(smearmosh PRIVATE ${FFMPEG_LIBRARIES})
endif()
find_package(Threads REQUIRED)
target_link_libraries(smearmosh PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(NOT MSVC)
  set_source_files_properties(src/mosh.cpp src/compositor.cpp src/lyrics.cpp src/transcribe.cpp PROPERTIES COMPILE_OPTIONS "-O3")
  set_source_files_properties(src/audio.cpp PROPERTIES COMPILE_OPTIONS "-w")
endif()

if(WIN32)
  target_link_libraries(smearmosh PRIVATE ole32 oleaut32 uuid strmiids shell32 comdlg32 advapi32 winhttp)
  set_target_properties(smearmosh PROPERTIES WIN32_EXECUTABLE TRUE)   # no console window
  if(MSVC)
    target_link_options(smearmosh PRIVATE /ENTRY:mainCRTStartup)
  endif()
endif()
if(MSVC)
  target_compile_options(smearmosh PRIVATE /W3 /O2 /utf-8)
  target_compile_options(smearmosh_core PRIVATE /utf-8)
else()
  target_compile_options(smearmosh PRIVATE -Wall -Wextra -O2)
  if(WIN32)
    # map file turns crash.log offsets back into function names
    target_link_options(smearmosh PRIVATE "-Wl,-Map=${CMAKE_BINARY_DIR}/smearmosh.map")
  endif()
endif()
if(APPLE)
  target_link_libraries(smearmosh PRIVATE "-framework OpenGL")
endif()

# ---- Windows virtual camera source (loaded by the Windows Frame Server) -------
# Fully static: the Frame Server can't see MSYS2's DLLs.
if(WIN32)
  add_library(smearmosh_vcam SHARED vcam_win/vcam_source.cpp vcam_win/vcam_source.def)
  set_target_properties(smearmosh_vcam PROPERTIES PREFIX "" OUTPUT_NAME "smearmosh_vcam")
  target_include_directories(smearmosh_vcam PRIVATE src)
  target_link_libraries(smearmosh_vcam PRIVATE mfplat mfuuid ole32 uuid advapi32)
  if(NOT MSVC)
    target_link_options(smearmosh_vcam PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  add_dependencies(smearmosh smearmosh_vcam)
endif()

# Headless CPU-renderer self test (no window / GPU needed)
add_executable(smearmosh_cputest tests/cpu_test.cpp)
target_link_libraries(smearmosh_cputest PRIVATE smearmosh_core)

# Edit, datamosh, sound and update logic (no window needed)
add_executable(smearmosh_edittest EXCLUDE_FROM_ALL tests/edit_test.cpp src/project.cpp src/compositor.cpp src/mosh.cpp
  src/audio.cpp src/decoder.cpp src/updater.cpp src/platform.cpp src/image_io.cpp src/phonetics.cpp src/transcribe.cpp src/embed_lyrics.c)
target_link_libraries(smearmosh_edittest PRIVATE smearmosh_core whisper Threads::Threads ${CMAKE_DL_LIBS})
if(TARGET PkgConfig::FFMPEG)
  target_link_libraries(smearmosh_edittest PRIVATE PkgConfig::FFMPEG)
endif()
if(WIN32)
  target_link_libraries(smearmosh_edittest PRIVATE ole32 oleaut32 uuid strmiids shell32 comdlg32 advapi32 winhttp)
endif()
add_executable(smearmosh_lyricstest EXCLUDE_FROM_ALL tests/lyrics_test.cpp src/transcribe.cpp src/phonetics.cpp src/embed_lyrics.c
  src/project.cpp src/audio.cpp src/updater.cpp src/platform.cpp src/image_io.cpp)
target_link_libraries(smearmosh_lyricstest PRIVATE smearmosh_core whisper Threads::Threads ${CMAKE_DL_LIBS})
if(TARGET PkgConfig::FFMPEG)
  target_link_libraries(smearmosh_lyricstest PRIVATE PkgConfig::FFMPEG)
endif()
if(WIN32)
  target_link_libraries(smearmosh_lyricstest PRIVATE ole32 oleaut32 uuid strmiids shell32 comdlg32 advapi32 winhttp)
endif()
