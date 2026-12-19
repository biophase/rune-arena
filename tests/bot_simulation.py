"""Integration tests for the shipped binary and the tournament driver. No display required."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

EXE = Path(sys.argv.pop(1)).resolve()
LAB = Path(__file__).resolve().parents[1] / "tools" / "bot_lab.py"


class BotSimulation(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.work = Path(work.name)
        self.env = dict(os.environ, HOME=work.name, XDG_CONFIG_HOME=work.name)
        self.env.pop("DISPLAY", None)
        self.env.pop("WAYLAND_DISPLAY", None)

    def simulate(self, *args, error=None):
        result = subprocess.run([EXE, "--headless", *args], env=self.env, cwd=self.work,
                                text=True, capture_output=True, timeout=90)
        if error is not None:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(error, result.stderr)
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
            return json.loads(result.stdout)

    def lab(self, command, folder, *args):
        result = subprocess.run([sys.executable, LAB, command, "--binary", EXE, "--out", folder, *args],
                                env=self.env, cwd=self.work, text=True, capture_output=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stderr)

    def report(self, folder):
        report = (folder / "report.html").read_text(encoding="utf-8")
        payload = report.split('<script id="data" type="application/json">')[1].split("</script>")[0]
        return json.loads(payload)

    def test_batch_isolation_and_trace(self):
        flags = ["--map", "classic", "--seconds", "80", "--red", "balanced,duelist",
                 "--blue", "guardian,berserker"]
        series = self.simulate(*flags, "--seed", "31", "--matches", "2")
        single = self.simulate(*flags, "--seed", "32", "--trace", "steps.jsonl", "--trace-hz", "2")
        self.assertEqual(series["matches"][1], single["matches"][0])
        self.assertFalse(series["zone"])
        game = series["matches"][1]
        self.assertEqual(game["reason"], "timeout")
        self.assertEqual(game["ticks"], 80 * 60)
        red, blue = game["red"]["energy"], game["blue"]["energy"]
        self.assertGreater(min(red, blue), 0)
        self.assertEqual(game["winner"], "draw" if red == blue else "red" if red > blue else "blue")
        self.assertTrue(all(b["tiles_moved"] > 5 for b in game["players"]))
        self.assertTrue(any(b["deposits"] > 0 and b["altar_runes"] > 0 for b in game["players"]))
        self.assertTrue(any(b["spells"] for b in game["players"]))
        steps = [json.loads(s) for s in (self.work / "steps.jsonl").read_text().splitlines()]
        self.assertEqual(len(steps), 160)
        self.assertEqual(steps[-1]["tick"], game["ticks"])
        for side in ("red", "blue"):
            self.assertEqual(steps[-1][side], game[side])
            contributions = sum(b["castle_energy"] for b in game["players"] if b["team"] == side)
            self.assertAlmostEqual(contributions, game[side]["energy"], delta=0.02)
        for bot, final in zip(steps[-1]["players"], game["players"]):
            self.assertEqual(bot["loadout"], final["loadout"])
        self.assertEqual({b["role"] for b in steps[0]["players"]}, {"runner", "guard"})
        self.assertEqual(list(self.work.iterdir()), [self.work / "steps.jsonl"])

    def test_level_five(self):
        result = self.simulate("--map", "classic", "--seconds", "360", "--seed", "6", "--matches", "3",
                               "--team-size", "2", "--red", "guardian", "--blue", "guardian")
        for game in result["matches"]:
            self.assertEqual(game["reason"], "level_5")
            self.assertLess(game["ticks"], 360 * 60)
            self.assertEqual(max(game["red"]["level"], game["blue"]["level"]), 5)
            self.assertGreaterEqual(max(game["red"]["energy"], game["blue"]["energy"]), 2000)

    def test_kill_modes_and_limits(self):
        game = self.simulate("--map", "twinlane", "--mode", "kills", "--difficulty", "hard",
                             "--team-size", "4", "--seconds", "60")["matches"][0]
        self.assertEqual(len(game["players"]), 8)
        self.assertEqual(game["ticks"], 3600)
        self.assertTrue(any(b["damage"] > 0 for b in game["players"]))
        game = self.simulate("--map", "default_old", "--mode", "best", "--target-kills", "7",
                             "--no-zone", "--seconds", "1")["matches"][0]
        self.assertEqual((game["reason"], game["winner"]), ("limit", "draw"))
        game = self.simulate("--seconds", "1")["matches"][0]
        self.assertEqual((game["reason"], game["winner"]), ("timeout", "draw"))

    def test_altar_assignment(self):
        def opening(roster):
            self.simulate("--map", "islands", "--seconds", "1", "--seed", "10",
                          "--trace", "start.jsonl", "--red", roster, "--blue", roster)
            return json.loads((self.work / "start.jsonl").read_text())["players"]

        solo = opening("guardian")
        self.assertEqual(solo[0]["target"], solo[1]["target"])
        teams = opening("guardian,duelist")
        for side in ("red", "blue"):
            targets = {b["target"] for b in teams if b["team"] == side and b["task"] == "attune"}
            self.assertEqual(len(targets), 2)
            self.assertIn(solo[0]["target"], targets)

    def test_team_play_and_combat(self):
        game = self.simulate("--map", "twinlane", "--seconds", "180", "--seed", "41",
                             "--trace", "combat.jsonl", "--trace-hz", "5",
                             "--red", "guardian,duelist,pyromancer,tactician",
                             "--blue", "balanced,berserker,pyromancer,guardian")["matches"][0]
        players = game["players"]
        roles = {role for bot in players for role in bot["role_ticks"]}
        self.assertEqual(roles, {"runner", "guard", "support", "hunter"})
        tasks = {task for bot in players for task in bot["task_ticks"]}
        self.assertTrue({"attune", "deliver", "escort", "defend", "hunt"} <= tasks)
        for field in ("control_runes", "deposits", "role_changes", "dodges"):
            self.assertGreater(sum(bot[field] for bot in players), 0, field)
        self.assertGreaterEqual(len({spell for bot in players for spell in bot["spells"]}), 2)

        previous = {}
        carrier_deaths = 0
        with (self.work / "combat.jsonl").open() as trace:
            for line in trace:
                for bot in json.loads(line)["players"]:
                    prior = previous.get(bot["id"])
                    if not bot["alive"]:
                        self.assertEqual(bot["carrying"], 0)
                        if prior and prior["alive"] and prior["carrying"]:
                            carrier_deaths += 1
                            self.assertEqual(bot["loadout"], prior["loadout"])
                    previous[bot["id"]] = bot
        self.assertGreater(carrier_deaths, 0)

        game = self.simulate("--mode", "best", "--target-kills", "2", "--map", "classic", "--seed", "32",
                             "--red", "berserker,duelist", "--blue", "duelist,berserker")["matches"][0]
        self.assertEqual(game["reason"], "kills")
        self.assertGreaterEqual(max(game["red"]["kills"], game["blue"]["kills"]), 2)
        for field in ("equipment_pickups", "melee_hits"):
            self.assertGreater(sum(bot[field] for bot in game["players"]), 0, field)

    def test_errors(self):
        self.simulate("--map", "default_old", error="working altar")
        self.simulate("--seconds", "-1", error="Expected an integer")
        self.simulate("--mode", "other", error="Unknown mode")
        self.simulate("--blue", "missing", error="Unknown bot profile")
        self.simulate("--trace", "same", "--results", "./same", error="separate paths")
        (self.work / "invalid.json").write_text('{"bad":{"loot":2}}')
        self.simulate("--profiles", "invalid.json", error="ten traits")
        self.simulate("--profiles", "invalid.json", "--results", "./invalid.json", error="separate paths")

    def test_mirrored_tournament(self):
        self.lab("tournament", "league", "--maps", "islands,twinlane", "--seconds", "6", "--rounds", "2",
                 "--players", "balanced+guardian,berserker+pyromancer,tactician+duelist", "--team-size", "2")
        data = json.loads((self.work / "league/tournament.json").read_text())
        self.assertEqual(len(data["games"]), 24)
        stats = self.report(self.work / "league")
        self.assertEqual(stats["sides"], data["side_results"])
        self.assertEqual(len(stats["rows"]), 12)
        for row in data["standings"]:
            records = [r for r in stats["rows"] if r["name"] == row["name"]]
            self.assertEqual(row["points"], sum(r["points"] for r in records))
        self.assertEqual(sum(r["points"] for r in data["standings"]), 24)
        fixtures = {(g["red_name"], g["blue_name"], g["map"], g["seed"]) for g in data["games"]}
        self.assertEqual(len(fixtures), 24)
        self.assertEqual(set(data["side_results"]), {"islands", "twinlane"})
        for arena, sides in data["side_results"].items():
            self.assertEqual(sum(sides.values()), 12)
            for side in ("red", "blue", "draw"):
                self.assertEqual(sides[side], sum(g["map"] == arena and g["winner"] == side for g in data["games"]))
        for a, b, arena, seed in fixtures:
            self.assertIn((b, a, arena, seed), fixtures)

    def test_report_replay(self):
        self.lab("tournament", "league", "--maps", "classic", "--seconds", "180", "--seed", "32",
                 "--players", "berserker+duelist,duelist+berserker", "--team-size", "2",
                 "--mode", "best", "--target-kills", "1")
        folder = self.work / "league"
        rows = self.report(folder)["rows"]
        games = json.loads((folder / "tournament.json").read_text())["games"]
        self.assertTrue(any("closest" in row for row in rows))
        for row in rows:
            if "closest" not in row:
                continue
            replay = row["closest"]
            us = replay["side"]
            them = "blue" if us == "red" else "red"
            game = next(g for g in games if g[us + "_name"] == row["name"])
            self.assertEqual(game["winner"], them)
            self.assertEqual(game["seed"], replay["seed"])
            self.assertEqual(game["map"], row["arena"])
            self.assertEqual(game[us]["kills"], replay["ours"])
            self.assertEqual(game[them]["kills"], replay["theirs"])

    def test_resume_uses_the_saved_catalog(self):
        flags = ["--maps", "classic", "--seconds", "1", "--population", "3", "--opponents", "balanced",
                 "--team-size", "3", "--partners", "guardian,guardian", "--generations", "1"]
        # A custom candidate name already in the game catalog must still be usable
        # on resume if it was absent in the source catalog for this experiment.
        original = json.loads((LAB.parents[1] / "assets/bot_profiles.json").read_text())
        del original["vanguard"]
        (self.work / "custom.json").write_text(json.dumps(original))
        self.lab("evolve", "custom", *flags, "--profiles", "custom.json", "--name", "vanguard")
        first = (self.work / "custom/profiles.json").read_bytes()
        self.lab("evolve", "custom", *flags, "--resume", "--name", "vanguard")
        self.assertEqual((self.work / "custom/profiles.json").read_bytes(), first)

    def test_evolution_resume(self):
        flags = ["--maps", "classic", "--seconds", "40", "--population", "3", "--opponents", "balanced"]
        self.lab("evolve", "first", *flags, "--generations", "1")
        self.lab("evolve", "first", *flags, "--generations", "2", "--resume")
        self.lab("evolve", "second", *flags, "--generations", "2", "--jobs", "1")
        for file in ("profiles.json", "checkpoint.json", "validation.json"):
            self.assertEqual((self.work / "first" / file).read_bytes(), (self.work / "second" / file).read_bytes())
        checkpoint = json.loads((self.work / "first/checkpoint.json").read_text())
        self.assertEqual(len(checkpoint["history"]), 2)
        self.assertIn(checkpoint["history"][0][0], checkpoint["history"][1])
        self.assertEqual(json.loads((self.work / "first/validation.json").read_text())["first_seed"], 2)
        result = self.simulate("--profiles", "first/profiles.json", "--red", "evolved", "--seconds", "2")
        self.assertEqual(result["matches"][0]["players"][0]["profile"], "evolved")
        self.lab("evolve", "first", *flags, "--generations", "2", "--resume", "--validation-rounds", "3")
        validation = json.loads((self.work / "first/validation.json").read_text())
        self.assertEqual(validation["rounds"], 3)
        for key in ("base", "candidate"):
            self.assertEqual(sum(validation[key][k] for k in ("wins", "draws", "losses")), 6)


if __name__ == "__main__":
    unittest.main()
