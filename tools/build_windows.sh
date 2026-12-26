#!/usr/bin/env bash
# Build the Windows x64 playtest on an x86-64 Ubuntu workstation. Use the
# system's signed APT package metadata, without installing packages as root.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
cache="$root/build/mingw-sdk"
output="$root/build/windows"
if [[ -n "${STEAMWORKS_SDK_ROOT:-}" ]]; then output="$root/build/windows-partner"; fi
for tool in bwrap apt-cache apt-get dpkg-deb sha256sum cmake; do
    command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done
mkdir -p "$cache" "$output"
mounts=()
packages=(
    binutils-mingw-w64-x86-64 mingw-w64-common mingw-w64-x86-64-dev
    gcc-mingw-w64-base gcc-mingw-w64-x86-64-posix-runtime
    gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix
)
for package in "${packages[@]}"; do
    metadata=$(LC_ALL=C apt-cache --no-all-versions show "$package")
    version=$(awk '/^Version:/ {print $2; exit}' <<< "$metadata")
    sha=$(awk '/^SHA256:/ {print $2; exit}' <<< "$metadata")
    [[ "$sha" =~ ^[0-9a-f]{64}$ ]] || { echo "Missing APT metadata for $package" >&2; exit 1; }
    file="$cache/$sha.deb"
    if [[ ! -f "$file" ]]; then
        download=$(mktemp -d "$cache/download-XXXXXXXX")
        (cd "$download" && apt-get download "$package=$version")
        mv "$download"/*.deb "$file"
        rmdir "$download"
    fi
    printf '%s  %s\n' "$sha" "$file" | sha256sum --check --status ||
        { echo "Cached package failed verification: $file" >&2; exit 1; }
    mounts+=(--ro-bind "$file" "/packages/$package.deb")
done
for path in CMakeLists.txt cmake external src editor tools assets tests water_demo; do
    mounts+=(--ro-bind "$root/$path" "/source/$path")
done
if [[ -n "${STEAMWORKS_SDK_ROOT:-}" ]]; then
    mounts+=(--ro-bind "$STEAMWORKS_SDK_ROOT" /partner-sdk)
fi

# MinGW headers contain symlinks. Unpack into a temporary Linux filesystem
# even if the checkout is on exFAT. Stable paths keep incremental builds fast.
bwrap --unshare-all --die-with-parent --clearenv \
    --setenv PATH /mingw/usr/bin:/usr/bin:/bin --setenv HOME /tmp --setenv LC_ALL C.UTF-8 \
    --proc /proc --dev /dev --tmpfs /tmp --tmpfs /mingw --ro-bind /usr /usr --ro-bind /etc /etc \
    --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib64 /lib64 \
    "${mounts[@]}" --bind "$output" /build --chdir /build \
    /bin/sh -ec '
        for archive in /packages/*.deb; do dpkg-deb -x "$archive" /mingw; done
        # windres runs the unqualified target gcc as a preprocessor.
        ln -s x86_64-w64-mingw32-gcc-posix /mingw/usr/bin/x86_64-w64-mingw32-gcc
        set -- -DOGAN_WITH_STEAMWORKS=OFF
        if test -d /partner-sdk; then
            set -- -DOGAN_WITH_STEAMWORKS=ON -DSTEAMWORKS_SDK_ROOT=/partner-sdk
        fi
        cmake -S /source -B /build -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 \
            -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc-posix \
            -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++-posix \
            -DCMAKE_RC_COMPILER=x86_64-w64-mingw32-windres \
            -DCMAKE_EXE_LINKER_FLAGS="-static -static-libgcc -static-libstdc++" "$@"
        cmake --build /build --parallel 6 --target rune_arena network_tests playtest_tests
        x86_64-w64-mingw32-objdump -p /build/rune_arena.exe | grep "DLL Name:"
    '
echo "Build complete in $output"
