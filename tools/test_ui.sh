#!/usr/bin/env sh
set -eu
project=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
scratch=$(mktemp -d "${TMPDIR:-/tmp}/maylo-ui-test.XXXXXX")
trap 'rm -rf -- "$scratch"' EXIT HUP INT TERM
c++ -std=c++17 -I"$project/tests/portal_stubs" "$project/tests/portal_test.cpp" -o "$scratch/portal"
c++ -std=c++17 -DMAYLO_ENABLE_VOICE=1 -I"$project/tests/portal_stubs" "$project/tests/portal_test.cpp" -o "$scratch/portal-voice"
c++ -std=c++17 "$project/tests/controls.cpp" -o "$scratch/controls"
c++ -std=c++17 -I"$project/MayloQuotaDial" "$project/tests/idle_power.cpp" -o "$scratch/idle"
c++ -std=c++17 "$project/tests/boot_splash.cpp" -o "$scratch/plain-boot"
c++ -std=c++17 -D'MAYLO_BOOT_LABEL="YOUR LABEL"' -DEXPECT_CUSTOM_LABEL "$project/tests/boot_splash.cpp" -o "$scratch/custom-boot"
for test in picker page_order; do
  c++ -std=c++17 "$project/tests/$test.cpp" -o "$scratch/$test"
  "$scratch/$test"
done
"$scratch/portal"
"$scratch/portal-voice"
"$scratch/controls"
"$scratch/idle"
"$scratch/plain-boot"
"$scratch/custom-boot"
printf 'Portal (standard and voice), touch/provider selection, idle power, and boot splash tests passed.\n'
