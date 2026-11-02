#!/bin/sh
set -eu

program=${1:-./build/marble-hd}

help=$($program --help)
printf '%s\n' "$help" | grep -q -- '--fullscreen'
printf '%s\n' "$help" | grep -q -- '--bench-frames N'
if $program --headless --bench >/dev/null 2>&1; then
    printf 'mutually exclusive run modes were accepted\n' >&2
    exit 1
fi
if $program --preset invalid >/dev/null 2>&1; then
    printf 'invalid renderer preset was accepted\n' >&2
    exit 1
fi

short=$($program --headless --steps 1)
printf '%s\n' "$short" | grep -q ' steps=1 mode=1 '
printf '%s\n' "$short" | grep -q ' countdown=2.9917 '

ready=$($program --headless --steps 360)
printf '%s\n' "$ready" | grep -q ' time=75.0000 countdown=0.0000 '

started=$($program --headless --steps 361)
printf '%s\n' "$started" | grep -q ' time=74.9917 countdown=0.0000 '

long_a=$($program --headless --steps 1200)
long_b=$($program --headless --steps 1200)
test "$long_a" = "$long_b"
printf '%s\n' "$long_a" | grep -q 'state_hash='

for level in 1 2 3 4 5 6; do
    finish=$($program --headless --autoplay --level "$level" --steps 30000)
    printf '%s\n' "$finish" | grep -q "level=$level "
    printf '%s\n' "$finish" | grep -q ' mode=2 '
    printf '%s\n' "$finish" | grep -q 'falls=0 '
done

printf 'native smoke tests passed\n'

