#!/bin/bash
# A build step of the Mac app. MapLibre's release for the Mac asks for three libraries of Homebrew's
# that it never uses, so a Mac without them would not start Kannu, and lies in a folder that is no
# Mac framework, which Xcode refuses. This lays it out anew in the app, leads the three to a library
# of macOS's own, and signs it as the app is signed. src/docs/map.md, "MapLibre on the Mac".
set -euo pipefail

[ "$PLATFORM_NAME" = macosx ] || exit 0

released="$BUILT_PRODUCTS_DIR/MapLibre.framework"
framework="$TARGET_BUILD_DIR/$FRAMEWORKS_FOLDER_PATH/MapLibre.framework"
version="$framework/Versions/A"

rm -rf "${framework:?}"
mkdir -p "$version/Resources"
cp "$released/MapLibre" "$version/MapLibre"
for file in "$released"/*; do
  case "${file##*/}" in
    MapLibre | Headers | Modules | _CodeSignature) ;;
    *) cp -R "$file" "$version/Resources/" ;;
  esac
done
ln -s A "$framework/Versions/Current"
ln -s Versions/Current/MapLibre "$framework/MapLibre"
ln -s Versions/Current/Resources "$framework/Resources"

codesign --remove-signature "$version/MapLibre"
for library in libpng/lib/libpng16.16 jpeg-turbo/lib/libjpeg.8 webp/lib/libwebp.7; do
  xcrun install_name_tool -change "/opt/homebrew/opt/$library.dylib" /usr/lib/libz.1.dylib \
    "$version/MapLibre"
done
if xcrun otool -L "$version/MapLibre" | grep -E '^[[:space:]]+/(opt|usr/local)/'; then
  echo "error: MapLibre still asks for a library that is no part of macOS" >&2
  exit 1
fi

codesign --force --sign "${EXPANDED_CODE_SIGN_IDENTITY:--}" --timestamp=none --options runtime "$framework"
