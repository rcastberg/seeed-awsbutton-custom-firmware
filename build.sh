#!/bin/bash
# Compile a sketch into build/<sketch>/km0_km4_image2.bin.
# Usage: ./build.sh [sketch]        (default: button)
# The version stamped into the firmware is $VERSION, else taken from the git tag.
# Needs arduino-cli, python3, and network access the first time: the Realtek board package
# (about 700 MB) is installed into ./.arduino, or into $ARDUINO_DIR if set.
set -euo pipefail
repo=$(cd "$(dirname "$0")" && pwd)
sketch=${1:-button}
core=realtek:AmebaD
core_version=3.1.9
board=$core:Ai-Thinker_BW16

[ -d "$repo/$sketch" ] || { echo "no such sketch: $sketch" >&2; exit 1; }
command -v arduino-cli >/dev/null || {
    echo "arduino-cli not found: https://arduino.github.io/arduino-cli/latest/installation/" >&2
    exit 1
}

dir=${ARDUINO_DIR:-$repo/.arduino}
export ARDUINO_DIRECTORIES_DATA=$dir/data
export ARDUINO_DIRECTORIES_DOWNLOADS=$dir/data/staging
export ARDUINO_DIRECTORIES_USER=$dir/user
export ARDUINO_BOARD_MANAGER_ADDITIONAL_URLS=https://github.com/Ameba-AIoT/ameba-arduino-d/raw/master/Arduino_package/package_realtek_amebad_index.json

if [ ! -d "$dir/data/packages/realtek/hardware/AmebaD/$core_version" ]; then
    echo "installing $core $core_version into $dir"
    arduino-cli core update-index
    arduino-cli core install "$core@$core_version"
fi

tools=("$dir"/data/packages/realtek/tools/ameba_d_tools/*)
tools=${tools[-1]}
out=$repo/build/$sketch
# TEST_HANG=1: a deliberately broken button build, for trying the automatic rollback
[ -z "${TEST_HANG:-}" ] || { out=$repo/build/broken; VERSION=broken-test; }
mkdir -p "$out"
rm -f "$tools/km0_km4_image2.bin"
version=${VERSION:-$(git -C "$repo" describe --tags --dirty --always 2>/dev/null || echo dev)}
[[ $version =~ ^[A-Za-z0-9._+-]+$ ]] || { echo "bad version string: $version" >&2; exit 1; }
# where "Check for update" looks for releases: UPDATE_REPO, else the GitHub repository this was cloned from
update_repo=${UPDATE_REPO:-}
if [ -z "$update_repo" ] && [ -e "$repo/.git" ]; then # -e: never take the remote of a surrounding repository
    update_repo=$(git -C "$repo" remote get-url origin 2>/dev/null |
        sed -nE 's#^(git@github\.com:|(https|ssh)://([^/@]*@)?github\.com/)([^/]+/[^/]+)/?$#\4#p' |
        sed 's#\.git$##') || true
fi
update_repo=${update_repo:-rcastberg/seeed-awsbutton-custom-firmware}
[[ $update_repo =~ ^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$ ]] || { echo "bad UPDATE_REPO" >&2; exit 1; }
printf '#define FIRMWARE_VERSION "%s"\n#define UPDATE_REPO "%s"\n' "$version" "$update_repo" >"$repo/$sketch/version_gen.h"
[ -z "${TEST_HANG:-}" ] || echo '#define TEST_HANG 1' >>"$repo/$sketch/version_gen.h"
echo "version: $version"
echo "updates from: github.com/$update_repo"
# --clean: arduino-cli's cache keeps stale objects after files are renamed
arduino-cli compile --clean -b "$board" "$repo/$sketch"
cp "$tools/km0_km4_image2.bin" "$out/"
python3 -I "$repo/patch_wake.py" "$out/km0_km4_image2.bin" "$tools/bsp/image/PMU_bins/PA14/km0_image2_all.bin"
ls -l "$out/km0_km4_image2.bin"
