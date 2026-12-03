#!/usr/bin/env bash
# SMEARMOSH build for the "MSYS2 UCRT64" terminal.
# Re-run any time: installs anything missing, builds, copies DLLs, saves a git snapshot.
set -e
cd "$(dirname "$0")"

pacman -S --needed --noconfirm git mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf mingw-w64-ucrt-x86_64-ffmpeg

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build

# copy the DLLs the exe needs so it runs outside MSYS2
ldd build/smearmosh.exe | grep -i ucrt64 | awk '{print $3}' | xargs -I{} cp -u {} build/

# ---- git snapshot of every successful build ----
if [ ! -d .git ]; then
  git init -q
  git branch -M main
fi
git config user.name  >/dev/null || git config user.name  "ScarzXV"
git config user.email >/dev/null || git config user.email "scarzxv@users.noreply.github.com"
git add -A
if git diff --cached --quiet; then
  echo "git: no changes since last build"
else
  git commit -q -m "SMEARMOSH build $(date '+%Y-%m-%d %H:%M')"
  echo "git: saved $(git rev-parse --short HEAD)"
fi

echo "Done: $(pwd)/build/smearmosh.exe"
