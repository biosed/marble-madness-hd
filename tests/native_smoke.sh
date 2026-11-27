#!/bin/sh
set -eu

program=${1:-./build/marble-hd}

help=$($program --help)
printf '%s\n' "$help" | grep -q -- '--fullscreen'
printf '%s\n' "$help" | grep -q -- '--retro'
printf '%s\n' "$help" | grep -q -- '--iso-keys'
printf '%s\n' "$help" | grep -q -- '--mouse-sens'
printf '%s\n' "$help" | grep -q -- '--bench-frames N'
printf '%s\n' "$help" | grep -q -- '--arcade-preview practice|beginner'
printf '%s\n' "$help" | grep -q -- '--camera NAME'
if $program --headless --bench >/dev/null 2>&1; then
    printf 'mutually exclusive run modes were accepted\n' >&2
    exit 1
fi
if $program --mouse-sens 0 >/dev/null 2>&1 ||
   $program --mouse-sens 99 >/dev/null 2>&1; then
    printf 'out-of-range mouse sensitivity was accepted\n' >&2
    exit 1
fi
if $program --preset invalid >/dev/null 2>&1; then
    printf 'invalid renderer preset was accepted\n' >&2
    exit 1
fi
if $program --camera invalid >/dev/null 2>&1; then
    printf 'invalid camera profile was accepted\n' >&2
    exit 1
fi
if $program --headless --arcade-preview invalid >/dev/null 2>&1; then
    printf 'invalid arcade preview was accepted\n' >&2
    exit 1
fi
if $program --headless --level 1 --arcade-preview practice >/dev/null 2>&1; then
    printf 'normal and arcade preview level selectors were accepted together\n' >&2
    exit 1
fi

short=$($program --headless --steps 1)
printf '%s\n' "$short" | grep -q ' steps=1 mode=1 '
printf '%s\n' "$short" | grep -q ' countdown=2.9917 '

ready=$($program --headless --steps 360)
printf '%s\n' "$ready" | grep -q ' time=60.0000 countdown=0.0000 '

started=$($program --headless --steps 361)
printf '%s\n' "$started" | grep -q ' time=59.9917 countdown=0.0000 '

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

practice_notice=$($program --headless --arcade-preview practice --steps 1 \
    2>&1 >/dev/null)
printf '%s\n' "$practice_notice" | grep -q 'ARCADE TERRAIN PREVIEW - NOT EXACT'
printf '%s\n' "$practice_notice" | grep -q 'Practice state 0'
printf '%s\n' "$practice_notice" | grep -q 'route/goal'
printf '%s\n' "$practice_notice" | grep -q 'materials/fascia'
printf '%s\n' "$practice_notice" | grep -q '0.155 radius'
printf '%s\n' "$practice_notice" | grep -q 'exact arcade centre-box collision'
printf '%s\n' "$practice_notice" | grep -q 'no live arcade objects'

practice_start=$($program --headless --arcade-preview practice --steps 360 \
    2>/dev/null)
practice_a=$($program --headless --arcade-preview practice --steps 480 \
    2>/dev/null)
practice_b=$($program --headless --arcade-preview practice --steps 480 \
    2>/dev/null)
test "$practice_a" = "$practice_b"
printf '%s\n' "$practice_a" | grep -q 'level=preview-practice '
printf '%s\n' "$practice_a" | grep -q 'NOT EXACT: PRACTICE'
printf '%s\n' "$practice_a" | grep -q ' mode=1 '
printf '%s\n' "$practice_a" | grep -q ' radius=0.1550 '
test "$(printf '%s\n' "$practice_start" | sed -n 's/.* position=\([^ ]*\) .*/\1/p')" != \
    "$(printf '%s\n' "$practice_a" | sed -n 's/.* position=\([^ ]*\) .*/\1/p')"

beginner_notice=$($program --headless --arcade-preview beginner --steps 1 \
    2>&1 >/dev/null)
printf '%s\n' "$beginner_notice" | grep -q 'reviewed Beginner B0'
printf '%s\n' "$beginner_notice" | grep -q 'Beginner has no proxy bars'
beginner_start=$($program --headless --arcade-preview beginner --steps 360 \
    2>/dev/null)
beginner_a=$($program --headless --arcade-preview beginner --steps 480 \
    2>/dev/null)
beginner_b=$($program --headless --arcade-preview beginner --steps 480 \
    2>/dev/null)
test "$beginner_a" = "$beginner_b"
printf '%s\n' "$beginner_a" | grep -q 'level=preview-beginner '
printf '%s\n' "$beginner_a" | grep -q 'NOT EXACT: BEGINNER'
printf '%s\n' "$beginner_a" | grep -q ' mode=1 '
printf '%s\n' "$beginner_a" | grep -q ' radius=0.1550 '
test "$(printf '%s\n' "$beginner_start" | sed -n 's/.* position=\([^ ]*\) .*/\1/p')" != \
    "$(printf '%s\n' "$beginner_a" | sed -n 's/.* position=\([^ ]*\) .*/\1/p')"

for preview in practice beginner; do
    finish=$($program --headless --autoplay --arcade-preview "$preview" \
        --steps 12000 2>/dev/null)
    printf '%s\n' "$finish" | grep -q "level=preview-$preview "
    printf '%s\n' "$finish" | grep -q ' mode=2 '
    printf '%s\n' "$finish" | grep -q 'falls=0 '
    case $preview in
        practice)
            printf '%s\n' "$finish" | grep -q ' steps=1596 '
            printf '%s\n' "$finish" | grep -q 'state_hash=bbe175fce40a89f1'
            ;;
        beginner)
            printf '%s\n' "$finish" | grep -q ' steps=2358 '
            printf '%s\n' "$finish" | grep -q 'state_hash=3e235b247bdd3ab5'
            ;;
    esac
done

printf 'native smoke tests passed\n'

