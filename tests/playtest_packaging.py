"""Exercise packaging with tiny temporary build directories. Nothing is uploaded."""
import json
from pathlib import Path
import sys
import tarfile
import zipfile
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import prepare_playtest as package


class PackagingTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.options = SimpleNamespace(linux=self.root / "linux", windows=self.root / "windows",
                                       app_id=None, linux_depot=None, windows_depot=None, jobs=1,
                                       output=self.root / "package", no_build=True, archives=False)
        self.stamp = "abc123abc123"
        for platform, (name, _) in package.PLATFORMS.items():
            directory = self.root / platform
            directory.mkdir()
            (directory / "CMakeCache.txt").write_text("CMAKE_BUILD_TYPE:STRING=Release\n")
            (directory / "ogan-linked.txt").write_text(self.stamp)
            (directory / "ogan-build.txt").write_text(self.stamp)
            (directory / name).write_text(self.stamp)
            (directory / "steam_appid.txt").write_text("development only")

    def build(self):
        with patch.object(package, "checkout_id", return_value=self.stamp), \
             patch.object(package, "game_assets", return_value=[package.ASSETS / "OGAN-Icon.png"]):
            package.stage(self.options)
        return self.options.output

    def test_allowed_runtime_files(self):
        files = {path.relative_to(package.ASSETS).as_posix() for path in package.game_assets()}
        self.assertTrue({"OGAN-White.png", "OGAN-Elemental.png", "OGAN-Icon.png", "bot_profiles.json",
                         "maps/twinlane/exports/twinlane-terrain.png", "menu_animation/atlas.png"} <= files)
        self.assertFalse(any("temp-grid-layout/" in name or "archive/" in name for name in files))

    def test_integrity(self):
        output = self.build()
        data = json.loads((output / "manifest.json").read_text())
        self.assertEqual(self.stamp, data["build"])
        self.assertIn("windows/OGAN.exe", data["files"])
        self.assertIn("linux/OGAN", data["files"])
        self.assertFalse(any("steam_appid" in path for path in data["files"]))
        vdf = (output / "scripts/app_preview.vdf.in").read_text()
        self.assertIn('"Preview" "1"', vdf)
        self.assertIn("@PLAYTEST_APP_ID@", vdf)
        with self.assertRaisesRegex(ValueError, "Already exists"):
            self.build()
        extra = output / "content/linux/debug.log"
        extra.write_text("test")
        with self.assertRaisesRegex(ValueError, "debug.log"):
            package.verify(output)
        extra.unlink()
        (output / "content/linux/OGAN").write_text("changed")
        with self.assertRaisesRegex(ValueError, "linux/OGAN"):
            package.verify(output)

    def test_archives(self):
        self.options.archives = True
        output = self.build()
        with tarfile.open(next(output.glob("*.tar.gz"))) as linux:
            self.assertTrue(all(not info.uname and not info.gname for info in linux))
            self.assertEqual(linux.getmember("OGAN/OGAN").mode, 0o755)
            self.assertEqual(linux.getmember("OGAN/assets/OGAN-Icon.png").mode, 0o644)
        zip_path = next(output.glob("*.zip"))
        with zipfile.ZipFile(zip_path) as windows:
            self.assertIsNone(windows.testzip())
            self.assertEqual(windows.read("OGAN/OGAN.exe"), self.stamp.encode())
        zip_path.write_bytes(b"truncated")
        with self.assertRaisesRegex(ValueError, "changed archive"):
            package.verify(output)

    def test_steam_preview(self):
        self.options.app_id = 123456
        with self.assertRaisesRegex(ValueError, "DepotID"):
            self.build()
        self.options.linux_depot, self.options.windows_depot = 123457, 123458
        for platform in package.PLATFORMS:
            directory = self.root / platform
            with (directory / "CMakeCache.txt").open("a") as cache:
                cache.write("OGAN_WITH_STEAMWORKS:BOOL=ON\n")
            with self.assertRaisesRegex(ValueError, "Missing or empty file"):
                self.build()
            (directory / package.STEAM_RUNTIME[platform]).write_bytes(b"fixture")
        output = self.build()
        app = (output / "scripts/app_preview.vdf").read_text()
        self.assertIn('"AppID" "123456"', app)
        self.assertIn('"Preview" "1"', app)
        self.assertNotIn("SetLive", app)
        for platform, name in package.STEAM_RUNTIME.items():
            self.assertTrue((output / "content" / platform / name).is_file())
            self.assertIn(f'"depot_{platform}.vdf"', app)
            depot = (output / "scripts" / f"depot_{platform}.vdf").read_text()
            self.assertIn(f'"../content/{platform}"', depot)

    def test_stale(self):
        (self.options.windows / "rune_arena.exe").write_text("different build")
        with self.assertRaisesRegex(ValueError, "differs from this checkout"):
            self.build()
        (self.options.windows / "ogan-linked.txt").write_text("different")
        with self.assertRaisesRegex(ValueError, "Stale"):
            self.build()

    def test_pointer(self):
        (self.options.linux / "rune_arena").write_bytes(b"version https://git-lfs.github.com/spec/v1\n")
        with self.assertRaisesRegex(ValueError, "Git LFS"):
            self.build()


if __name__ == "__main__":
    unittest.main()
