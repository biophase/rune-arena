#!/usr/bin/env bash
# Build the native Linux depot against Valve's public runtime in a temporary
# rootless container. No Docker daemon, system installation or Steam login.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
version=4.0.20261110.268882
archive=com.valvesoftware.SteamRuntime.Sdk-amd64,i386-steamrt4-sysroot.tar.gz
expected=fe641e0281df1e7187c7b256a367f932fd9f8a2a99ca162211ed0f67dddadb57
sdk_dir="$root/build/steam-linux-sdk"
build_dir="$root/build/steam-linux"
if [[ -n "${STEAMWORKS_SDK_ROOT:-}" ]]; then build_dir="$root/build/steam-linux-partner"; fi
mkdir -p "$sdk_dir" "$build_dir"
sdk="$sdk_dir/$archive"
for tool in bwrap busybox sha256sum; do
    command -v "$tool" >/dev/null || { echo "Missing $tool (BusyBox must be statically linked)" >&2; exit 1; }
done
if ! printf '%s  %s\n' "$expected" "$sdk" | sha256sum --check --status 2>/dev/null; then
    echo "Downloading the public Steam Linux Runtime 4 SDK ($version, 1.12 GB)"
    curl --fail --location --retry 2 -o "$sdk.part" \
        "https://repo.steampowered.com/steamrt4/images/$version/$archive"
    printf '%s  %s\n' "$expected" "$sdk.part" | sha256sum --check
    mv "$sdk.part" "$sdk"
fi

# Only the build directory is writable. The SDK unpacks in memory so the
# checkout can live on a filesystem that lacks Linux symlinks.
mounts=()
for path in CMakeLists.txt cmake external src editor tools assets tests water_demo; do
    mounts+=(--ro-bind "$root/$path" "/source/$path")
done
if [[ -n "${STEAMWORKS_SDK_ROOT:-}" ]]; then
    mounts+=(--ro-bind "$STEAMWORKS_SDK_ROOT" /partner-sdk)
fi
bwrap --unshare-all --die-with-parent --clearenv \
    --setenv PATH /usr/bin:/bin --setenv HOME /tmp --setenv LC_ALL C.UTF-8 \
    --proc /proc --dev /dev --tmpfs /tmp \
    --ro-bind "$(command -v busybox)" /busybox --ro-bind "$sdk" /runtime.tar.gz \
    "${mounts[@]}" --bind "$build_dir" /build --chdir / \
    /busybox sh -ec '
        /busybox tar -xzo -f /runtime.tar.gz
        set -- -DOGAN_WITH_STEAMWORKS=OFF
        if test -d /partner-sdk; then
            set -- -DOGAN_WITH_STEAMWORKS=ON -DSTEAMWORKS_SDK_ROOT=/partner-sdk
        fi
        cat /etc/os-release
        cmake -S /source -B /build -DCMAKE_BUILD_TYPE=Release "$@"
        cmake --build /build --parallel 6 --target rune_arena network_tests playtest_tests
        ctest --test-dir /build -R "^(network_sessions|playtest_files)$" --output-on-failure --no-tests=error
        /build/rune_arena --headless --map twinlane_grass --mode kills --team-size 4 --matches 1 --seconds 12 --seed 193 --no-zone --results /build/steamrt-match.json
        /build/rune_arena --version
    '
echo "Build complete in $build_dir"
