#!/bin/sh
set -eu

if [ "$#" -ne 3 ]; then
    printf 'usage: %s BINARY DIST_ROOT WORKSPACE\n' "$0" >&2
    exit 2
fi

binary=$1
dist_root=$2
workspace=$3

case "$dist_root" in
    "$workspace"/dist/*) ;;
    *)
        printf 'refusing unsafe distribution path: %s\n' "$dist_root" >&2
        exit 2
        ;;
esac

if [ ! -x "$binary" ]; then
    printf 'distribution binary is missing: %s\n' "$binary" >&2
    exit 1
fi

rm -rf -- "$dist_root"
mkdir -p -- "$dist_root/lib" "$dist_root/assets" "$dist_root/shaders"
install -m 755 -- "$binary" "$dist_root/marble-hd"

copy_runtime_library()
{
    library=$1
    path=$(ldd "$binary" | awk -v wanted="$library" '$1 == wanted { print $3; exit }')
    if [ -z "$path" ] || [ ! -f "$path" ]; then
        printf 'unable to resolve runtime library: %s\n' "$library" >&2
        exit 1
    fi
    install -m 755 -- "$path" "$dist_root/lib/$library"
}

copy_runtime_library libSDL3.so.0
copy_runtime_library libSDL3_mixer.so.0

if [ -d "$workspace/assets/hd" ]; then
    cp -R -- "$workspace/assets/hd" "$dist_root/assets/hd"
fi

commit=$(git -C "$workspace" rev-parse HEAD 2>/dev/null || printf unknown)
architecture=$(uname -m)
{
    printf 'Marble HD native build\n'
    printf 'architecture=%s\n' "$architecture"
    printf 'commit=%s\n' "$commit"
    printf 'platform=Linux\n'
    printf 'primary_release=x86_64 Fedora 44 Bazzite\n'
} > "$dist_root/BUILDINFO.txt"

printf 'prepared %s\n' "$dist_root"
