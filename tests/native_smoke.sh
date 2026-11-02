#!/bin/sh
set -eu

program=${1:-./build/marble-hd}

short=$($program --headless --steps 1)
printf '%s\n' "$short" | grep -q ' steps=1 mode=1 '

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

