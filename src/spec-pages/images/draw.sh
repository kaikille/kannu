#!/usr/bin/env bash
# Draws the pages' icons from the app's icon, and the picture that a shared link shows from
# opened-level.png, a page of the specs with one level open, 600 by 590 at twice that in pixels.
# Needs rsvg-convert, ImageMagick and Noto Sans. Usage: src/spec-pages/images/draw.sh
set -euo pipefail

cd "$(dirname "$0")"
icon=../../apple/Kannu/Assets.xcassets/AppIcon.appiconset/icon-ios-1024.png

magick "$icon" -resize 96x96 -strip ../site/icon.png
magick "$icon" -resize 180x180 -strip ../site/touch-icon.png

png() { printf 'data:image/png;base64,'; base64 -w0; }
rsvg-convert --unlimited -o ../site/share.png <<SVG
<svg xmlns="http://www.w3.org/2000/svg" width="1200" height="630" font-family="Noto Sans" fill="#faf3e4">
  <defs>
    <linearGradient id="sky"><stop stop-color="#0a1e3e"/><stop offset="1" stop-color="#164280"/></linearGradient>
    <clipPath id="page"><rect x="590" y="80" width="560" height="600" rx="16"/></clipPath>
    <clipPath id="icon"><rect x="80" y="112" width="128" height="128" rx="29"/></clipPath>
  </defs>
  <rect width="1200" height="630" fill="url(#sky)"/>
  <image x="80" y="112" width="128" height="128" clip-path="url(#icon)" href="$(magick "$icon" -resize 256x256 png:- | png)"/>
  <text x="78" y="344" font-size="64" font-weight="700">Kannu's specs</text>
  <path d="M82 384c60-26 110-20 160 0s110 20 160 0" fill="none" stroke="#e8944a" stroke-width="10" stroke-linecap="round"/>
  <text x="80" y="456" font-size="32">Click a text to read</text>
  <text x="80" y="500" font-size="32">what is under it</text>
  <g clip-path="url(#page)">
    <rect x="590" y="80" width="560" height="600" fill="#fbfbfd"/>
    <image x="590" y="80" width="560" height="551" href="$(png <opened-level.png)"/>
  </g>
</svg>
SVG
