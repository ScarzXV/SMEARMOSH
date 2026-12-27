#!/usr/bin/env bash
# Builds the public release zip for scarz.cc, in the "MSYS2 UCRT64" terminal.
#
# Uses an LGPL build of FFmpeg (BtbN/FFmpeg-Builds) instead of MSYS2's, because MSYS2's FFmpeg is
# GPLv3 (it bundles x264) and can't be shipped inside a closed-source app.
# Output: dist/SMEARMOSH-v<version>-setup.exe, dist/SMEARMOSH-v<version>-win64.zip, dist/SHA256SUMS.txt
set -e
cd "$(dirname "$0")"
VERSION=$(sed -n 's/.*kAppVersion = "\([^"]*\)".*/\1/p' src/common.h)
NAME="SMEARMOSH-v$VERSION-win64"
FF=third_party/ffmpeg-lgpl

pacman -S --needed --noconfirm git zip unzip mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf
# NSIS (installer builder): UCRT64 package if it exists, else the MINGW64 one
pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-nsis 2>/dev/null || pacman -S --needed --noconfirm mingw-w64-x86_64-nsis
MAKENSIS=$(command -v makensis || ls /mingw64/bin/makensis.exe /ucrt64/bin/makensis.exe 2>/dev/null | head -1)

if [ ! -d "$FF" ]; then
  echo "Downloading LGPL FFmpeg..."
  curl -L --fail -o /tmp/ffmpeg-lgpl.zip \
    https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-lgpl-shared.zip
  rm -rf /tmp/ffmpeg-lgpl && mkdir -p /tmp/ffmpeg-lgpl && unzip -q /tmp/ffmpeg-lgpl.zip -d /tmp/ffmpeg-lgpl
  mv /tmp/ffmpeg-lgpl/ffmpeg-*-lgpl-shared "$FF"
fi

PKG_CONFIG_LIBDIR="$PWD/$FF/lib/pkgconfig" PKG_CONFIG_PATH="$PWD/$FF/lib/pkgconfig" \
  cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-release

rm -rf "dist/$NAME" && mkdir -p "dist/$NAME/licenses" dist/symbols
cp build-release/smearmosh.exe build-release/smearmosh_vcam.dll "dist/$NAME/"
cp "$FF"/bin/*.dll "dist/$NAME/"
# compiler runtime DLLs from MSYS2 (never its FFmpeg)
PATH="$PWD/$FF/bin:$PATH" ldd build-release/smearmosh.exe | awk '{print $3}' | grep -i '/ucrt64/' \
  | grep -viE '/(av|sw|postproc)[a-z]*-[0-9]+\.dll' | xargs -r -I{} cp -u {} "dist/$NAME/"
cp "$FF/LICENSE.txt" "dist/$NAME/licenses/FFmpeg-LGPL.txt"
cp third_party/fonts/OFL.txt "dist/$NAME/licenses/JetBrainsMono-OFL.txt"
cp release/THIRD_PARTY_NOTICES.txt "dist/$NAME/licenses/"
cp release/README.txt "dist/$NAME/README.txt"
cp build-release/smearmosh.map dist/symbols/smearmosh-v$VERSION.map 2>/dev/null || true

(cd dist && rm -f "$NAME.zip" && zip -qr "$NAME.zip" "$NAME")

# installer: Program Files, Start Menu + Desktop shortcuts, optional virtual camera, uninstaller
SETUP="SMEARMOSH-v$VERSION-setup.exe"
(cd installer && "$MAKENSIS" -V2 -DVERSION="$VERSION" -DSRCDIR="$(cygpath -w "$PWD/../dist/$NAME")" \
  -DOUTFILE="$(cygpath -w "$PWD/../dist/$SETUP")" smearmosh.nsi)

(cd dist && sha256sum "$SETUP" "$NAME.zip" > SHA256SUMS.txt)
echo
echo "Installer: $(pwd)/dist/$SETUP"
echo "Zip:       $(pwd)/dist/$NAME.zip"
cat dist/SHA256SUMS.txt
