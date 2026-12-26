#!/usr/bin/env python3
"""Assemble clean OGAN builds and local SteamPipe previews. Never sign in or upload."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "assets"
# Maps are selected deliberately. A new editor project isn't a release candidate
# until it has been added here.
MAPS = ("U-turn", "islands_2", "twinlane", "twinlane_grass", "default_old.png", "islands.png")
LICENSES = {
    "ENet.txt": "external/enet/LICENSE",
    "PlatformFolders.txt": "external/PlatformFolders/LICENSE",
    "GLFW.txt": "external/raylib/src/external/glfw/LICENSE.md",
    "nlohmann-json.txt": "external/json/LICENSE.MIT",
    "raygui.txt": "external/raygui/LICENSE",
    "raylib.txt": "external/raylib/LICENSE",
    "sounds.txt": "assets/sfx/spell-credits.txt",
}
# Paths assembled at runtime instead of given as literals under src/.
DYNAMIC = (
    "menu_animation/frames.json", "menu_animation/atlas.png",
    "sprite_sheet_aseprite.json",
    "32x32_shore_modular/exports/32x32_shore-footprint.png",
    "128x128_water_modular/exports/128x128_water-depth.json",
    "128x128_water_modular/exports/128x128_water-normal.json",
)
# An optional alternate name for the tree shadow in older Aseprite exports.
OPTIONAL = "128x128_tree_modular/exports/128x128_tree_modular-layer_2.json"
SUFFIXES = {".png", ".json", ".ogg", ".wav", ".mp3", ".fs", ".vs", ".frag", ".vert"}
STEAM_RUNTIME = {"linux": "libsteam_api.so", "windows": "steam_api64.dll"}
PLATFORMS = {"linux": ("rune_arena", "OGAN"), "windows": ("rune_arena.exe", "OGAN.exe")}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def verify_source(path):
    check(path.is_file() and path.stat().st_size, f"Missing or empty file {path}")
    with path.open("rb") as f:
        check(not f.read(48).startswith(b"version https://git-lfs.github.com/"),
              f"Git LFS pointer at {path}. Fetch the actual assets first.")


def game_assets():
    """Follow the engine's literal paths and the sheet-to-atlas dependencies."""
    todo = [ASSETS / file for file in DYNAMIC]
    for source in (ROOT / "src").rglob("*"):
        if source.suffix not in (".h", ".cpp"):
            continue
        for name in re.findall(r'"assets/([^"\n]+)"', source.read_text(encoding="utf-8")):
            path = ASSETS / name
            if path.suffix not in SUFFIXES or (name == OPTIONAL and not path.exists()):
                continue
            todo.append(path)
    todo.extend((ASSETS / "shaders/water").glob("*.vert"))
    todo.extend((ASSETS / "shaders/water").glob("*.frag"))
    for name in MAPS:
        path = ASSETS / "maps" / name
        if name.endswith(".png"):
            todo.append(path)
            continue
        for suffix in ("terrain.png", "objects.png", "loot.json"):
            layer = path / "exports" / f"{name}-{suffix}"
            if suffix != "loot.json" or layer.exists():
                todo.append(layer)

    used = set()
    while todo:
        path = todo.pop()
        if path in used:
            continue
        check(path.resolve().is_relative_to(ASSETS) and ".." not in path.parts and
              path.suffix in SUFFIXES and not any(p.startswith((".", "_")) for p in path.relative_to(ASSETS).parts),
              f"Unexpected runtime reference {path}")
        verify_source(path)
        used.add(path)
        if path.suffix == ".json":
            sheet = json.loads(path.read_text(encoding="utf-8"))
            if isinstance(sheet, dict):
                todo.extend(path.parent / f for f in sheet.get("modular_sheets", []))
                image = sheet.get("texture") or sheet.get("meta", {}).get("image")
                if image:
                    todo.append(path.parent / image)
    return sorted(used)


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            sha.update(chunk)
    return sha.hexdigest()


def manifest(content):
    result = {}
    for path in sorted(content.rglob("*")):
        check(not path.is_symlink(), f"Unexpected symlink {path}")
        if path.is_file():
            result[path.relative_to(content).as_posix()] = digest(path)
    return result


def verify(package):
    metadata = json.loads((package / "manifest.json").read_text(encoding="utf-8"))
    check(not (package / "content").is_symlink(), "Unexpected linked content directory")
    actual = manifest(package / "content")
    changed = {key for key, sha in metadata["files"].items() if actual.get(key) != sha}
    extra = set(actual) - metadata["files"].keys()
    check(not changed and not extra and actual,
          f"Changed, missing or unexpected content {sorted(changed | extra)}")
    check(metadata["platforms"] and set(metadata["platforms"]).issubset(PLATFORMS), "Unexpected platform list")
    for p in metadata["platforms"]:
        runtime = package / "content" / p / STEAM_RUNTIME[p]
        check(runtime.is_file() == metadata.get("steamworks", False), f"Unexpected Steam runtime state for {p}")
        app = package / "content" / p / PLATFORMS[p][1]
        check(app.is_file() and (p != "linux" or app.stat().st_mode & stat.S_IXUSR),
              f"Missing executable or execute bit {app}")
    for name, sha in metadata.get("archives", {}).items():
        file = package / name
        check(Path(name).name == name and not file.is_symlink() and file.is_file() and digest(file) == sha,
              f"Missing or changed archive {name}")
    print(f"OGAN {metadata['build']} verified {len(actual)} files")


def steam_scripts(directory, build_id, app_id, depots):
    """Always generate a preview. Unassigned IDs produce inert templates."""
    directory.mkdir()
    suffix = "" if app_id else ".in"
    rows = []
    for system, number in depots.items():
        depot = number or f"@{system.upper()}_DEPOT@"
        file = f"depot_{system}.vdf"
        rows.append(f'        "{depot}" "{file}"')
        (directory / (file + suffix)).write_text(f'''"DepotBuild"
{{
    "DepotID" "{depot}"
    "ContentRoot" "../content/{system}"
    "FileMapping"
    {{
        "LocalPath" "*"
        "DepotPath" "."
        "Recursive" "1"
    }}
}}
''', encoding="utf-8")
    (directory / ("app_preview.vdf" + suffix)).write_text(f'''"AppBuild"
{{
    "AppID" "{app_id or '@PLAYTEST_APP_ID@'}"
    "Desc" "OGAN Playtest {build_id}"
    "Preview" "1"
    "ContentRoot" "../content"
    "BuildOutput" "../steampipe-output"
    "Depots"
    {{
{chr(10).join(rows)}
    }}
}}
''', encoding="utf-8")


def archive(package, system, build_id):
    root = package / "content" / system
    stem = package / f"OGAN-{system}-{build_id}"
    filename = stem.with_suffix(".tar.gz" if system == "linux" else ".zip")
    if system == "linux":
        # Do not put the developer's OS account, group or checkout permissions
        # in a distributable. On some shared filesystems every image is 0777.
        def clean(info):
            info.uid = info.gid = 0
            info.uname = info.gname = ""
            info.mode = 0o755 if info.isdir() or info.name == "OGAN/OGAN" else 0o644
            return info

        with tarfile.open(filename, "w:gz") as bundle:
            bundle.add(root, arcname="OGAN", filter=clean)
    else:
        with zipfile.ZipFile(filename, "w", zipfile.ZIP_DEFLATED) as bundle:
            for path in sorted(root.rglob("*")):
                if path.is_file():
                    bundle.write(path, "OGAN/" + path.relative_to(root).as_posix())
    return filename


def checkout_id():
    output = subprocess.run(["cmake", "-P", "cmake/BuildId.cmake"], cwd=ROOT, check=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    result = output.stdout.strip().splitlines()[-1]
    check(re.fullmatch(r"[a-f0-9]{12}", result), "Could not read the current build ID")
    return result


def cache_enabled(cache, name):
    return bool(re.search(rf"^{name}:BOOL=(ON|TRUE|1|YES)$", cache, re.M | re.I))


def stage(options):
    builds = {p: getattr(options, p).resolve() for p in PLATFORMS if getattr(options, p)}
    check(builds, "Select a configured Release build with --linux or --windows")
    depots = {p: getattr(options, p + "_depot") for p in builds}
    ids = [options.app_id, *depots.values()]
    if any(n is not None for n in ids):
        check(all(n and 0 < n < 2**32 for n in ids), "Supply a positive Playtest AppID and a DepotID for each OS")
        check(len(set(depots.values())) == len(depots), "Use distinct platform depots")
    for p in PLATFORMS:
        check(p in builds or getattr(options, p + "_depot") is None, "A depot needs its platform build")
    check(options.jobs > 0, "Provide at least one build job")
    build_id = checkout_id()
    programs = {}
    runtime = {}
    for platform, directory in builds.items():
        cache = (directory / "CMakeCache.txt").read_text(encoding="utf-8")
        check(not cache_enabled(cache, "OGAN_WITH_GNS"), "Package the standard build. GNS is a local test dependency.")
        check("CMAKE_BUILD_TYPE:STRING=Release" in cache or "CMAKE_CONFIGURATION_TYPES:" in cache,
              f"Configure {directory} in Release mode")
        if not options.no_build:
            subprocess.run(["cmake", "--build", str(directory), "--config", "Release", "--parallel",
                            str(options.jobs), "--target", "rune_arena"], check=True)
        name = PLATFORMS[platform][0]
        binary_dir = directory / "Release" if "CMAKE_CONFIGURATION_TYPES:" in cache else directory
        program = binary_dir / name
        verify_source(program)
        stamp = (binary_dir / "ogan-linked.txt").read_text().strip()
        check(re.fullmatch(r"[a-f0-9]{12}", stamp) and stamp == (directory / "ogan-build.txt").read_text().strip(),
              f"Stale {platform} executable. Rebuild before packaging.")
        check(stamp == build_id and stamp.encode() in program.read_bytes(),
              f"The {platform} executable differs from this checkout. Rebuild before packaging.")
        if cache_enabled(cache, "OGAN_WITH_STEAMWORKS"):
            runtime[platform] = binary_dir / STEAM_RUNTIME[platform]
            verify_source(runtime[platform])
        programs[platform] = program

    check(not runtime or runtime.keys() == programs.keys(), "Use the same Steamworks option on each platform")
    assets = game_assets()
    target = (options.output or ROOT / "build" / "playtest" / build_id).resolve()
    check(not target.exists(), f"Already exists {target}. Choose a fresh --output directory.")
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ogan-", dir=target.parent) as temp:
        package = Path(temp) / "package"
        for platform, program in programs.items():
            dest = package / "content" / platform
            dest.mkdir(parents=True)
            out = dest / PLATFORMS[platform][1]
            shutil.copyfile(program, out)
            if platform in runtime:
                shutil.copyfile(runtime[platform], dest / STEAM_RUNTIME[platform])
            if platform == "linux":
                out.chmod(0o755)
            for path in assets:
                file = dest / path.relative_to(ROOT)
                file.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, file)
            (dest / "licenses").mkdir()
            for name, file in LICENSES.items():
                verify_source(ROOT / file)
                shutil.copyfile(ROOT / file, dest / "licenses" / name)
            print(f"{platform} {sum(p.stat().st_size for p in dest.rglob('*') if p.is_file()) / 2**20:.1f} MiB")
        steam_scripts(package / "scripts", build_id, options.app_id, depots)
        metadata = {"build": build_id, "platforms": list(builds), "steamworks": bool(runtime),
                    "files": manifest(package / "content")}
        if options.archives:
            archives = [archive(package, platform, build_id) for platform in builds]
            metadata["archives"] = {file.name: digest(file) for file in archives}
        (package / "manifest.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
        verify(package)
        package.rename(target)
    print(f"Ready at {target}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in PLATFORMS:
        parser.add_argument("--" + name, type=Path, help=f"Configured {name} CMake build directory")
        parser.add_argument("--" + name + "-depot", type=int)
    parser.add_argument("--app-id", type=int, help="Valve-assigned Playtest AppID (omit for templates)")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--no-build", action="store_true", help="Reuse previously built executables")
    parser.add_argument("--output", type=Path, help="New directory for all output")
    parser.add_argument("--archives", action="store_true", help="Also make local .tar.gz / .zip archives")
    parser.add_argument("--verify", type=Path, help="Check all content against an existing manifest and exit")
    args = parser.parse_args()
    if args.verify:
        verify(args.verify)
    else:
        stage(args)


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"Playtest preparation failed. {error}")
