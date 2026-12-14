#!/usr/bin/env sh
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
scratch=$(mktemp -d "${TMPDIR:-/tmp}/maylo-preview.XXXXXX")
trap 'rm -rf -- "$scratch"' EXIT HUP INT TERM
c++ -std=c++17 -O2 "$root/preview/render.cpp" -o "$scratch/render"
(cd "$scratch" && ./render)
ffmpeg -hide_banner -loglevel error -y -framerate 10 -i "$scratch/frame%03d.ppm" \
  -filter_complex "split[a][b];[a]palettegen=max_colors=144[p];[b][p]paletteuse=dither=bayer:bayer_scale=3" \
  -map_metadata -1 -loop 0 "$root/docs/rotation.gif"
ffmpeg -hide_banner -loglevel error -y -i "$scratch/poster0.ppm" -i "$scratch/poster1.ppm" \
  -i "$scratch/poster2.ppm" -i "$scratch/poster3.ppm" \
  -filter_complex 'xstack=inputs=4:layout=0_0|w0_0|0_h0|w0_h0' \
  -map_metadata -1 -frames:v 1 "$root/docs/faces.png"
ffmpeg -hide_banner -loglevel error -y -i "$scratch/selected-two.ppm" -i "$scratch/selected-one.ppm" \
  -filter_complex 'hstack=inputs=2' -map_metadata -1 -frames:v 1 "$root/docs/provider-selection.png"
