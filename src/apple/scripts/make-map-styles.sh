#!/bin/sh
# Makes the live map's two styles in Kannu/MapStyles from OpenFreeMap's Liberty and Dark: without
# Liberty's layers of places, with every name in the local language, and with Dark's missing icons
# and faint streets and names mended. map-licenses.txt beside them names their makers.
# Usage, from the repository root: src/apple/scripts/make-map-styles.sh
set -eu

styles="$(cd "$(dirname "$0")/../Kannu/MapStyles" && pwd)"
work="$(mktemp -d "${TMPDIR:-/tmp}/kannu.XXXXXX")"
cd "$work"

for style in liberty dark; do
    curl --fail --silent --show-error --output "$style.json" "https://tiles.openfreemap.org/styles/$style"
done

# One layer on each line, so that a change can be read.
layout='
def lines: "{\n  \"version\": 8,\n"
    + ([("sources", "glyphs", "sprite") as $key | "  \"\($key)\": \(.[$key] | tojson),\n"] | add)
    + "  \"layers\": [\n" + ([.layers[] | "    " + tojson] | join(",\n")) + "\n  ]\n}";
def locally: .layers |= map(
    if (.layout["text-field"] | tostring | contains("name")) then .layout["text-field"] = ["get", "name"] else . end);
'

jq -r "$layout"'
.layers |= map(select(.["source-layer"] != "poi")) | locally | lines
' liberty.json > "$styles/map-light.json"

jq -r "$layout"'
def colour($ids; $key; $value): .layers |= map(if IN(.id; $ids[]) then .paint[$key] = $value else . end);
del(.sources.ne2_shaded)
| .layers |= map(
    if (.layout["icon-image"] | tostring | contains("circle-11"))
    then .layout["icon-image"] |= (tojson | gsub("circle-11"; "circle_11") | fromjson) else . end
    | if .paint["fill-pattern"] == "wood-pattern" then del(.paint["fill-pattern"]) else . end
    | if (.id | startswith("place_")) then .paint["text-color"] = "rgb(180,180,180)" else . end)
| colour(["highway_name_other", "highway_name_motorway", "water_name"]; "text-color"; "rgb(150,150,150)")
| colour(["water_name"]; "text-halo-color"; "rgba(0,0,0,0.7)")
| colour(["highway_path", "highway_minor"]; "line-color"; "rgb(44,44,46)")
| colour(["highway_major_inner", "highway_major_subtle", "highway_motorway_subtle"]; "line-color"; "rgb(58,58,60)")
| colour(["building"]; "fill-color"; "rgb(22,22,23)")
| colour(["water"]; "fill-color"; "rgb(24,30,40)")
| colour(["waterway"]; "line-color"; "rgb(24,30,40)")
| locally | lines
' dark.json > "$styles/map-dark.json"

for file in "$styles/map-light.json" "$styles/map-dark.json"; do jq empty "$file"; done
