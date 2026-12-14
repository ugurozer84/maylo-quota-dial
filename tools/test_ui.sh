#!/usr/bin/env sh
set -eu
project=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
scratch=$(mktemp -d "${TMPDIR:-/tmp}/maylo-ui-test.XXXXXX")
trap 'rm -rf -- "$scratch"' EXIT HUP INT TERM
c++ -std=c++17 -I"$project/tests/portal_stubs" "$project/tests/portal_test.cpp" -o "$scratch/portal"
c++ -std=c++17 "$project/tests/controls.cpp" -o "$scratch/controls"
"$scratch/portal"
"$scratch/controls"
printf 'Portal and touch/provider-selection tests passed.\n'
