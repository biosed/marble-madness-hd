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

is_windows=0
case "$binary" in
    *.exe) is_windows=1 ;;
esac

if [ "$is_windows" -eq 1 ]; then
    install -m 755 -- "$binary" "$dist_root/marble-hd.exe"
    if command -v ldd >/dev/null 2>&1; then
        ldd "$binary" | awk '/=>/ && ($3 ~ /^\/(ucrt64|mingw64|mingw32)\// || tolower($1) ~ /^sdl3\.dll$/) { print $3 }' | sort -u | while read -r dll_path; do
            if [ -n "$dll_path" ] && [ -f "$dll_path" ]; then
                install -m 755 -- "$dll_path" "$dist_root/$(basename "$dll_path")"
            fi
        done
    fi
    if [ ! -f "$dist_root/SDL3.dll" ]; then
        sdl_bindir=$(pkg-config --variable=bindir sdl3 2>/dev/null || true)
        if [ -n "$sdl_bindir" ] && [ -f "$sdl_bindir/SDL3.dll" ]; then
            install -m 755 -- "$sdl_bindir/SDL3.dll" "$dist_root/SDL3.dll"
        else
            sdl_libdir=$(pkg-config --variable=libdir sdl3 2>/dev/null || true)
            if [ -n "$sdl_libdir" ] && [ -f "$sdl_libdir/../bin/SDL3.dll" ]; then
                install -m 755 -- "$sdl_libdir/../bin/SDL3.dll" "$dist_root/SDL3.dll"
            else
                printf 'unable to locate SDL3.dll for Windows package\n' >&2
                exit 1
            fi
        fi
    fi
else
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
fi

if [ -d "$workspace/assets/hd" ]; then
    cp -R -- "$workspace/assets/hd" "$dist_root/assets/hd"
fi

commit=$(git -C "$workspace" rev-parse HEAD 2>/dev/null || printf unknown)
architecture=$(uname -m)
platform=$(uname -s)
{
    printf 'Marble HD native build\n'
    printf 'architecture=%s\n' "$architecture"
    printf 'commit=%s\n' "$commit"
    printf 'platform=%s\n' "$platform"
} > "$dist_root/BUILDINFO.txt"

printf 'prepared %s\n' "$dist_root"
