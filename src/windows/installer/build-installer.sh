#!/usr/bin/env bash
# Makes the test version's installer from what collect.ps1 packed on Windows. Runs on Linux with
# Docker, after build-marmot-c.sh, whose sources hold the licence texts of what is in marmot_c.dll.
#   build-installer.sh <installer-input.tar>
# makes src/windows/build/installer/Kannu-windows-test-installer-<date>-<commit>.exe, and only of
# sources that are on the public main branch.
#   build-installer.sh --trial <installer-input.tar>
# makes Kannu-windows-trial-installer-<date>-<time>.exe of any build, for a test on one's own
# machine. Its first page says that it is a trial.
set -euo pipefail

trial=
[[ "$1" != --trial ]] || { trial=1; shift; }
input=$(realpath "$1")
here="$(cd "$(dirname "$0")" && pwd)"
windows="$(dirname "$here")"
repository="$(cd "$windows/../.." && pwd)"
address=https://github.com/kaikille/kannu
work="$windows/build/installer"
stage="$work/input"
marmot_image=$(sed -n 's/^image=//p' "$windows/build-marmot-c.sh")
nsis_image=kannu-installer:nsis-3.11

# The terms under which Microsoft gives the runtime to those who use it.
runtime_terms_url=https://visualstudio.microsoft.com/wp-content/uploads/2026/07/Visual-C-V14-License-Redistributable_and_Runtime_ENU-2-1.docx
runtime_terms_sha256=08651651a7602fc7c0e2763de0fde1ff9f868df2780597cd1775ee9d6441c783

# Rust packages that came without their licence text, which their repository holds at the commit
# that .cargo_vcs_info.json in the package names.
raw=https://raw.githubusercontent.com
notices="
jsonschema-regex-0.56.0 $raw/Stranger6667/jsonschema/1e244c994dd81a1feb7801556a813c6bf2d45dad/LICENSE 117829c3ca21efb132d81a44b55363d395ab8eea18526873bc828da4c0e5f038
jsonschema-value-0.56.0 $raw/Stranger6667/jsonschema/1e244c994dd81a1feb7801556a813c6bf2d45dad/LICENSE 117829c3ca21efb132d81a44b55363d395ab8eea18526873bc828da4c0e5f038
nostr-0.44.8 $raw/rust-nostr/nostr/a86ce27c3b4d0dcab186a707336237653a01b114/LICENSE a333d394b9f31b6ca64d08f3048a8a38125c181d68d3d376c4ddf988cffd12d2
uuid-simd-0.8.0 $raw/Nugine/simd/d74c030d9dc4f3cae02146d1f497ff62726ef09a/LICENSE 71674605ec4c087fe9eb534e3e4f9e26eb2e4aabcd76a29fd156c6a844d44b3d
vsimd-0.8.0 $raw/Nugine/simd/d74c030d9dc4f3cae02146d1f497ff62726ef09a/LICENSE 71674605ec4c087fe9eb534e3e4f9e26eb2e4aabcd76a29fd156c6a844d44b3d
"

mkdir -p "$work/notices"
[[ ! -e "$stage" ]] || rm -r "$stage"
mkdir "$stage"
tar -xf "$input" -C "$stage"
licences="$stage/licences"

# The build that takes --test-relay, whose text Kannu.exe holds in UTF-16.
test_relay=
if LC_ALL=C grep -qaP -e "$(sed 's/./&\\x00/g' <<< '--test-relay')" "$stage/app/Kannu.exe"; then
  test_relay=1
fi

folders=(src/apple/Kannu/Assets.xcassets src/linux src/windows)
sources_at() { # <commit>
  git -C "$repository" ls-tree -r --format='%(objectname) %(path)' "$1" -- "${folders[@]}" | LC_ALL=C sort
}
if [[ -n "$trial" ]]; then
  source_name=trial
  source_address="$address, with changes that are not there"
  pass_on=
  trial_text="This file is a trial. It was made of source that is not published, so do not give it to anyone."
  [[ -z "$test_relay" ]] || trial_text+=" It can be started on a test relay in place of the public ones."
else
  [[ -z "$test_relay" ]] || { echo "This is the build for a test relay, which is given to nobody." >&2; exit 1; }
  # What Windows built, and this folder, which works here.
  {
    tr -d '\r' < "$stage/sources.txt" | grep -v ' src/windows/installer/'
    git -C "$repository" ls-files -co --exclude-standard src/windows/installer |
      while IFS= read -r file; do
        echo "$(git -C "$repository" hash-object "$file") $file"
      done
  } | LC_ALL=C sort > "$work/sources"
  main=$(git ls-remote "$address.git" refs/heads/main | cut -f1)
  git -C "$repository" cat-file -e "$main^{commit}" || { echo "Fetch the public main branch first." >&2; exit 1; }
  commit=
  for candidate in "$main" $(git -C "$repository" rev-list "$main" -- "${folders[@]}"); do
    if sources_at "$candidate" | cmp -s - "$work/sources"; then
      commit=$candidate
      break
    fi
  done
  if [[ -z "$commit" ]]; then
    echo "No commit of the public main branch has these sources. Against its newest, ${main:0:7}:" >&2
    diff <(sources_at "$main") "$work/sources" | sed -n 's/^\([<>]\) [0-9a-f]* /\1 /p' | sort -u -k2 | head -40 >&2
    exit 1
  fi
  source_name=${commit:0:7}
  source_address="$address/tree/$commit"
  pass_on="Kannu's licence lets you pass the program on together with the Microsoft libraries in this file. Microsoft's own terms for them, below, apply as well."
  trial_text=
fi

fetch() { # <file> <address> <sha256>
  [[ -f "$1" ]] || curl -fsSL -o "$1" "$2"
  echo "$3  $1" | sha256sum -c --quiet
}
runtime_terms="$work/visual-cpp-runtime-terms.docx"
fetch "$runtime_terms" "$runtime_terms_url" "$runtime_terms_sha256"
# Word keeps the numbers of a list outside the text. In this file they are those of list 17, which
# the style ListParagraph is in unless a paragraph says otherwise: 1. then a. then (i).
unzip -p "$runtime_terms" word/document.xml | sed 's/<\/w:p>/\n/g' | LC_ALL=C awk '
  {
    level = -1
    if (/<w:pStyle w:val="ListParagraph"/) level = 0
    if (match($0, /<w:ilvl w:val="[0-9]/)) level = substr($0, RSTART + RLENGTH - 1, 1)
    if (/<w:numId w:val="0"/) level = -1
    mark = ""
    if (/<w:numId w:val="20"/) mark = "    - "
    else if (level >= 0) {
      count[level]++
      for (deeper = level + 1; deeper < 9; deeper++) count[deeper] = 0
      if (level == 0) mark = count[0] ". "
      if (level == 1) mark = "    " substr("abcdefghijklmnopqrstuvwxyz", count[1], 1) ". "
      if (level == 2) mark = "        (" substr("iiiiii", 1, count[2]) ") "
    }
    gsub(/<w:tab\/>/, "\t")
    gsub(/<[^>]*>/, "")
    if ($0 != "") print mark $0
    else print ""
  }' | sed -e 's/&lt;/</g' -e 's/&gt;/>/g' -e 's/&quot;/"/g' -e 's/&amp;/\&/g' \
    > "$licences/visual-cpp-runtime.txt"

while read -r crate url sha256; do
  [[ -z "$crate" ]] || fetch "$work/notices/$crate.txt" "$url" "$sha256"
done <<< "$notices"
cp "$repository/LICENSE" "$licences/kannu.txt"
cp "$repository/LICENSE-APP-STORE-EXCEPTION" "$licences/kannu-app-store-exception.txt"
cp "$repository/LICENSE-WINDOWS-EXCEPTION" "$licences/kannu-windows-libraries-exception.txt"
cp "$repository/LICENSE-PROSE" "$licences/kannu-pictures-and-texts.txt"
docker run --rm --init --name kannu-installer-licences --network none \
  -v "$windows/build/marmot-c/mdk:/src:ro" -v "$windows/build/marmot-c/rust:/rust:ro" \
  -v "$here/marmot-licences.sh:/marmot-licences.sh:ro" -v "$work/notices:/notices:ro" \
  -v "$licences:/out" -e RUSTUP_HOME=/rust/rustup -e CARGO_HOME=/rust/cargo -w /src \
  "$marmot_image" bash /marmot-licences.sh /out

version=$(sed -n 's/^project(kannu_windows VERSION \([0-9.]*\).*/\1/p' "$windows/CMakeLists.txt")
program="$stage/app/Kannu.exe"
built=$(LC_ALL=C date -u -r "$program" '+%-d %b %Y %H:%M UTC')
if [[ -n "$trial" ]]; then
  output="Kannu-windows-trial-installer-$(date -u -r "$program" +%F-%H%M).exe"
else
  output="Kannu-windows-test-installer-$(date -u -r "$program" +%F)-$source_name.exe"
fi

# Windows' text box wants its own line ends and, for UTF-8, a byte order mark.
{
  printf '\xef\xbb\xbf'
  { sed -e "s|@VERSION@|$version|" -e "s|@BUILT@|$built|" -e "s|@SOURCE@|$source_address|" \
      -e "s|@TRIAL@|$trial_text|" -e "s|@PASS_ON@|$pass_on|" "$here/terms.txt"
    echo
    cat "$licences/windows-app-sdk.txt"
    printf '\n\n'
    cat "$licences/visual-cpp-runtime.txt"; } | sed -e '1!s/^\xef\xbb\xbf//' -e 's/\r$//' -e 's/$/\r/'
} > "$stage/terms.txt"

# The files by name, so that a removal deletes what the installer wrote and nothing else.
mv "$licences" "$stage/app/licences"
(cd "$stage/app" && find . -type d -printf '%P\n' | LC_ALL=C sort) > "$work/folders"
while IFS= read -r folder; do
  windows_folder="${folder:+\\${folder//\//\\}}"
  echo "SetOutPath \"\$Target$windows_folder\""
  (cd "$stage/app/$folder" && find . -maxdepth 1 -type f -printf '%P\n' | LC_ALL=C sort) |
    while IFS= read -r file; do
      echo "File \"\${INPUT}/app/${folder:+$folder/}$file\""
      echo "!insertmacro DELETE_FILE \"\$INSTDIR$windows_folder\\$file\"" >&3
    done
done < "$work/folders" > "$stage/install-files.nsh" 3> "$stage/uninstall-files.nsh"
LC_ALL=C sort -r "$work/folders" | while IFS= read -r folder; do
  [[ -z "$folder" ]] || echo "RMDir \"\$INSTDIR\\${folder//\//\\}\""
done >> "$stage/uninstall-files.nsh"

docker build -q -t "$nsis_image" "$here" > /dev/null
docker run --rm --init --name kannu-installer --network none \
  -v "$work:/work" -v "$here:/installer:ro" "$nsis_image" bash -euc "
    convert -size 164x314 xc:'#F3F3F3' \( '/work/input/kannu.ico[4]' -resize 96x96 \) \
      -gravity center -composite -type truecolor BMP3:/work/input/side.bmp
    makensis -V2 -INPUTCHARSET UTF8 -WX -DVERSION='$version' -DBUILT='$built' \
      -DBUILD=$(date -r "$program" +%s) -DSOURCE='$source_name' \
      -DSIZE_KB=$(du -sk --apparent-size "$stage/app" | cut -f1) -DINPUT=/work/input \
      -DOUTPUT='/work/$output' /installer/kannu.nsi"
ls -l "$work/$output"
