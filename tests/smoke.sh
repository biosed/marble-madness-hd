#!/bin/sh
set -eu

program=${1:-./build/marble-native}
rom=${2:-Marble Madness (Europe).nes}
scene_file=$(mktemp /tmp/marble-scene.XXXXXX.json)
trap 'rm -f "$scene_file"' EXIT HUP INT TERM

info=$($program --rom "$rom" --info)
printf '%s\n' "$info" | grep -q 'mapper: 7 (AxROM)'
printf '%s\n' "$info" | grep -q 'reset: $ffcd'

boot=$($program --rom "$rom" --headless --frames 120)
printf '%s\n' "$boot" | grep -q 'frame_hash=66940702a9d4d4a1'

menu=$($program --rom "$rom" --headless --frames 600 --dump-scene "$scene_file")
printf '%s\n' "$menu" | grep -q 'frame_hash=ab298e9ed1ec81a1'
grep -q '"schema": 1' "$scene_file"
grep -q '"sprites":' "$scene_file"

printf 'smoke tests passed\n'

