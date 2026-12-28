#!/usr/bin/env bash
# Makes the map's two styles, app/src/main/assets/map/, from OpenFreeMap's Liberty and Dark, as
# src/docs/map.md says under "Drawing the map": without the layers of places, and with every name in the
# language of its country. Needs jq. Usage: make-map-styles.sh LIBERTY DARK, two files fetched from
# https://tiles.openfreemap.org/styles/liberty and https://tiles.openfreemap.org/styles/dark
set -euo pipefail

out="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/app/src/main/assets/map"
mkdir -p "$out"

make_style() {
  jq --compact-output '
    .layers |= map(
      select(."source-layer" != "poi")
      | if (.layout["text-field"] | tostring | contains("name:nonlatin"))
        then .layout["text-field"] = ["get", "name"] else . end)
  ' "$1" > "$2"
  # A style that changed its way of picking a name would go on showing English ones.
  ! grep -E 'name_en|name:(non)?latin|"poi"' "$2"
}

make_style "$1" "$out/light.json"
make_style "$2" "$out/dark.json"
