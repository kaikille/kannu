#!/usr/bin/env bash
# Builds Marmot C for Windows on x86_64 from MDK's source, since MDK's releases hold no Windows
# build. Runs on Linux with Docker, in the image mstorsjo/llvm-mingw, and puts what
# src/windows/CMakeLists.txt reads in src/windows/build/deps/marmot-c-windows-<version>:
# include/marmot.h, lib/marmot_c.lib, bin/marmot_c.dll and bin/libunwind.dll.
set -euo pipefail

# The release src/linux/CMakeLists.txt pins, and the commit its manifest.json names.
version=0.21.0
commit=abf100f10bcea1a1766210cfd85b2af559478682
linux_zip_sha256=5f665925e7ec1ccd179fa92c262527f8f32e38ca735f89d357b3f5cdfe108910
image=mstorsjo/llvm-mingw:20261215
target=x86_64-pc-windows-gnullvm

here="$(cd "$(dirname "$0")" && pwd)"
work="$here/build/marmot-c"
out="$here/build/deps/marmot-c-windows-$version"
mkdir -p "$work/rust" "$work/target" "$out/include" "$out/lib" "$out/bin"

if [[ ! -d "$work/mdk/.git" ]]; then
  git init -q "$work/mdk"
  git -C "$work/mdk" remote add origin https://github.com/marmot-protocol/mdk.git
fi
if [[ "$(git -C "$work/mdk" rev-parse -q --verify HEAD || true)" != "$commit" ]]; then
  git -C "$work/mdk" fetch -q --depth 1 origin "$commit"
  git -C "$work/mdk" checkout -q --detach FETCH_HEAD
fi

# marmot.h is cbindgen's output, the same on every system, so it comes from the Linux release.
linux_dir="$here/../linux/build/deps/marmot-c/marmot-c-$version"
if [[ ! -f "$linux_dir/include/marmot.h" ]]; then
  zip="$work/marmot-c-linux-x86_64-$version.zip"
  curl -fsSL -o "$zip" "https://github.com/marmot-protocol/mdk/releases/download/marmotc-v$version/marmot-c-linux-x86_64-$version.zip"
  echo "$linux_zip_sha256  $zip" | sha256sum -c --quiet
  (cd "$work" && cmake -E tar xf "$zip" "marmot-c-$version/include/marmot.h")
  linux_dir="$work/marmot-c-$version"
fi
cp "$linux_dir/include/marmot.h" "$out/include/"

# MDK's release command, with the Rust that MDK's rust-toolchain.toml names and the Odin
# compiler its install script pins. Odin asks for a Windows SDK to target Windows, yet its object
# build reads nothing from it, so an empty folder does.
docker run --rm --init --name kannu-marmot-c-windows \
  -v "$work/mdk:/src" -v "$work/rust:/rust" -v "$work/target:/target" -v "$out:/out" \
  -e RUSTUP_HOME=/rust/rustup -e CARGO_HOME=/rust/cargo -e CARGO_TARGET_DIR=/target \
  -e TARGET="$target" -w /src "$image" bash -euo pipefail -c '
    export PATH="/rust/cargo/bin:$PATH"
    if ! command -v rustup >/dev/null; then
      curl --proto "=https" --tlsv1.2 -sSf https://sh.rustup.rs |
        sh -s -- -y --no-modify-path --default-toolchain none --profile minimal
    fi
    rustup toolchain install --profile minimal "$(sed -n "s/^channel = \"\(.*\)\"/\1/p" rust-toolchain.toml)"
    rustup target add "$TARGET"
    [[ -x /rust/odin/odin ]] || bash scripts/install-odin.sh /rust/odin
    export ODIN=/rust/odin/odin ODIN_WINDOWS_SDK_ROOT=/tmp/empty-sdk
    mkdir -p "$ODIN_WINDOWS_SDK_ROOT"
    t="${TARGET//-/_}"
    export "CARGO_TARGET_${t^^}_LINKER=x86_64-w64-mingw32-clang"
    export "CC_$t=x86_64-w64-mingw32-clang" "CXX_$t=x86_64-w64-mingw32-clang++"
    export "AR_$t=x86_64-w64-mingw32-ar" "RANLIB_$t=x86_64-w64-mingw32-ranlib"
    export "RC_$t=x86_64-w64-mingw32-windres"
    cargo rustc --release --locked -p marmot-c --lib --crate-type cdylib --target "$TARGET"

    # An import library that link.exe of Visual Studio reads, from what the DLL exports.
    dll="/target/$TARGET/release/marmot_c.dll"
    llvm-readobj --coff-exports "$dll" | sed -n "s/^ *Name: //p" > /tmp/exports
    { echo "LIBRARY marmot_c.dll"; echo "EXPORTS"; cat /tmp/exports; } > /tmp/marmot_c.def
    llvm-dlltool -m i386:x86-64 -d /tmp/marmot_c.def -D marmot_c.dll -l /out/lib/marmot_c.lib
    cp "$dll" /opt/llvm-mingw/x86_64-w64-mingw32/bin/libunwind.dll /out/bin/
    echo "marmot_c.dll exports $(wc -l < /tmp/exports) functions"
  '
ls -l "$out"/*/
