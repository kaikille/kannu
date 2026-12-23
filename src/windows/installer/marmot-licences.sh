#!/usr/bin/env bash
# Writes the licence texts of everything linked into marmot_c.dll and of libunwind.dll. Runs in the
# image that build-marmot-c.sh builds with, on the sources that build left, with no network.
# /notices holds the licence texts of packages that carry none, by <package>-<version>.
#   marmot-licences.sh <out folder>
set -euo pipefail
export PATH="/rust/cargo/bin:$PATH"
out=$1
mingw=/opt/llvm-mingw
rust_doc=$(echo /rust/rustup/toolchains/*/share/doc/rust)
common=/usr/share/common-licenses

cp /src/LICENSE "$out/marmot.txt"
cp /rust/odin/LICENSE "$out/odin.txt"
cp "$mingw/LICENSE.TXT" "$out/libunwind.txt"
cp "$mingw/x86_64-w64-mingw32/share/mingw32/COPYING.MinGW-w64-runtime.txt" "$out/mingw-w64-runtime.txt"
cp "$rust_doc/COPYRIGHT-library.html" "$out/rust-standard-library.html"

work=$(mktemp -d)
cargo tree --offline --locked -p marmot-c --target x86_64-pc-windows-gnullvm -e normal \
  --prefix none --no-dedupe --format '{p}|{l}|{r}' | sort -u > "$work/tree"
# openssl-sys and libsqlite3-sys compile the C code they carry.
cargo tree --offline --locked -p marmot-c --target x86_64-pc-windows-gnullvm -e normal,build \
  --prefix none --no-dedupe --format '{p}|{l}|{r}' | sort -u | grep '^openssl-src ' >> "$work/tree"

declare -A users
add() { # <text> <crate>
  local sum
  sum=$(tr -d '\r' < "$1" | sed 's/[[:space:]]*$//' | sha256sum | cut -d' ' -f1)
  [[ -f "$work/$sum" ]] || tr -d '\r' < "$1" > "$work/$sum"
  [[ " ${users[$sum]:-} " == *" $2 "* ]] || users[$sum]="${users[$sum]:+${users[$sum]} }$2"
}

list="$work/list"
while IFS='|' read -r package licence repository; do
  read -r name version _ <<< "$package"
  version=${version#v}
  crate="$name-$version"
  case "$package" in
    *'(/src/'*) continue ;;
    *'(http'*)
      address=${package##*(}
      address=${address%)}
      repository=${address%%\?*}
      revision=${address##*#}
      root=$(echo "/rust/cargo/git/checkouts/$(basename "$repository" .git)"-*/"${revision:0:7}")
      folders=("$root")
      [[ -d "$root/$name" ]] && folders+=("$root/$name")
      ;;
    *) folders=(/rust/cargo/registry/src/*/"$crate") ;;
  esac
  [[ -d "${folders[0]}" ]] || { echo "no source of $crate" >&2; exit 1; }
  printf '%s %s: %s, %s\n' "$name" "$version" "$licence" \
    "${repository:-https://crates.io/crates/$name}" >> "$list"

  found=
  while IFS= read -r text; do
    add "$text" "$crate"
    found=1
  done < <(find "${folders[@]}" \( -name .git -o -name .github \) -prune -o -maxdepth 5 -type f \
    \( -iname 'licen[sc]e*' -o -iname 'copying*' -o -iname 'notice*' -o -iname 'unlicen[sc]e*' \
    -o -iname 'copyright*' \) -not -name '*.yml' -not -name '*.rs' -print |
    case "$package" in *'(http'*) grep -E "^${folders[0]}/[^/]*$|^${folders[0]}/$name/" ;; *) cat ;; esac)
  if [[ -z "$found" ]]; then
    case "$licence" in
      MIT)
        # The MIT licence asks for the package's own copyright notice.
        [[ -f "/notices/$crate.txt" ]] || {
          echo "no licence text in $crate: add it to the notices in build-installer.sh" >&2
          cat "${folders[0]}/.cargo_vcs_info.json" >&2
          exit 1
        }
        add "/notices/$crate.txt" "$crate"
        ;;
      Apache-2.0 | CC0-1.0 | MPL-2.0) add "$common/$licence" "$crate" ;;
      Unlicense) add "$(echo /rust/cargo/registry/src/*/memchr-*/UNLICENSE | cut -d' ' -f1)" "$crate" ;;
      *) echo "no licence text for $crate: $licence" >&2; exit 1 ;;
    esac
  fi
done < "$work/tree"

{
  echo "The Rust packages in marmot_c.dll, each with its licence and where its source is. The"
  echo "licence texts follow, each under the packages it came with."
  echo
  cat "$list"
  for sum in "${!users[@]}"; do
    printf '%s %s\n' "$(echo "${users[$sum]}" | wc -w)" "$sum"
  done | sort -k1,1nr -k2 | while read -r _ sum; do
    printf '\n%s\n' "================================================================"
    echo "${users[$sum]}" | fold -s -w 100
    printf '%s\n\n' "----------------------------------------------------------------"
    cat "$work/$sum"
  done
} > "$out/marmot-packages.txt"
echo "$(wc -l < "$list") packages, ${#users[@]} licence texts"
