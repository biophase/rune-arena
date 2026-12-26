"""Integration tests for the shipped binary and the tournament driver. No display required."""

import csv
import gzip
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest

EXE = Path(sys.argv.pop(1)).resolve()
LAB = Path(__file__).resolve().parents[1] / "tools" / "bot_lab.py"
CLASSIC = str(Path(__file__).resolve().parent / "fixtures" / "classic.png")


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
        flags = ["--map", CLASSIC, "--seconds", "80", "--red", "balanced,duelist",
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
        result = self.simulate("--map", CLASSIC, "--seconds", "360", "--seed", "6", "--matches", "3",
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
            # Give the teams time to bank a charge. A one-second match
            # deliberately skips attunement in favor of a last-second kill.
            self.simulate("--map", "islands", "--seconds", "60", "--seed", "10",
                          "--trace", "start.jsonl", "--red", roster, "--blue", roster)
            with (self.work / "start.jsonl").open() as trace:
                return json.loads(next(trace))["players"]

        solo = opening("guardian")
        self.assertEqual(solo[0]["target"], solo[1]["target"])
        teams = opening("guardian,duelist")
        for side in ("red", "blue"):
            targets = {b["target"] for b in teams if b["team"] == side and b["task"] == "attune"}
            self.assertEqual(len(targets), 2)
            self.assertIn(solo[0]["target"], targets)

    def test_team_play_and_combat(self):
        game = self.simulate("--map", "twinlane", "--seconds", "300", "--seed", "41",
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

        game = self.simulate("--mode", "best", "--target-kills", "2", "--map", CLASSIC, "--seed", "32",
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
        for invalid in ("AA", "A", "H", "Z", "FWEH", "F,FH,", ",W", "F,AA"):
            self.simulate("--red-loadout", invalid, error="Invalid castle loadout")

        self.simulate("--blue-loadout", "W,F", error="More loadouts than team members")

    def test_team_purchases(self):
        flags = ("--team-size", "3", "--seconds", "3", "--red", "balanced", "--blue", "guardian")
        control = self.simulate(*flags)
        game = self.simulate(*flags, "--red-loadout", "W,-,F", "--blue-loadout", "F,W")
        self.assertEqual((game["red_loadout"], game["blue_loadout"]), ("W,-,F", "F,W"))
        def first(data, team):
            return [p["purchases"][0]["skills"] for p in data["matches"][0]["players"] if p["team"] == team]
        self.assertEqual(first(game, "red"), ["W", first(control, "red")[1], "F"])
        self.assertEqual(first(game, "blue"), ["F", "W", first(control, "blue")[2]])

    def test_purchase_trials(self):
        # Also exercise a saved ten-trait catalog. Trial assignments must
        # not change the path to the shop, even when they include mastery.
        original = dict.fromkeys(("aggression", "objective", "control", "retreat", "prediction",
                                  "reserve", "loot", "dodge", "water", "combo"), .55)
        (self.work / "classic.json").write_text(json.dumps({"classic": original}))
        flags = ("--map", "islands", "--mode", "castle", "--seconds", "300", "--seed", "26",
                 "--red", "classic", "--blue", "classic", "--profiles", "classic.json", "--trace-hz", "3")
        control = self.simulate(*flags, "--trace", "control.jsonl")["matches"][0]
        changed = self.simulate(*flags, "--trace", "changed.jsonl", "--red-loadout", "KMH")["matches"][0]
        original = control["players"][0]["purchases"]
        assigned = changed["players"][0]["purchases"]
        first = next(i for i, p in enumerate(original) if len(p["skills"]) == 3)
        self.assertEqual(assigned[:first], original[:first])
        self.assertEqual(assigned[first], dict(original[first], skills="HMK"))
        with (self.work / "control.jsonl").open() as a, (self.work / "changed.jsonl").open() as b:
            for left, right in zip(a, b):
                if json.loads(left)["tick"] >= original[first]["tick"]:
                    break
                self.assertEqual(left, right)

    def test_mirrored_loadout_trials(self):
        args = [sys.executable, LAB.with_name("bot_balance.py"), "--binary", EXE, "--out", "trials",
                "--maps", "islands", "--modes", "castle", "--sizes", "2", "--seconds", "1",
                "--jobs", "2", "--arms", "W,F,K,EA,HMK"]
        for extra in ([], ["--resume"]):
            subprocess.run([*args, *extra], cwd=self.work, env=self.env, check=True, capture_output=True, timeout=30)
        with gzip.open(self.work / "trials/part0000.json.gz", "rt") as file:
            a, b = json.load(file)
        self.assertEqual((a["reverse"], b["reverse"]), (False, True))
        for key in ("seed", "arena", "team", "rivals", "mode"):
            self.assertEqual(a[key], b[key])
        for row in (a, b):
            self.assertEqual(set(row["results"]), {"auto", "F", "W", "K"})
            for key in "FWK":
                self.assertEqual(row["results"][key]["purchases"][0]["skills"], key)

        subprocess.run([sys.executable, LAB.with_name("bot_report.py"), "trials", "--out", "summary",
                        "--reference", "trials"],
                       env=self.env, cwd=self.work, check=True, capture_output=True, timeout=30)
        directory = self.work / "summary"
        page = (directory / "index.html").read_text(encoding="utf-8")
        payload = json.loads(page.split('<script id="data" type="application/json">')[1].split("</script>")[0])
        self.assertEqual(payload["simulations"], 8)
        self.assertEqual(payload["previous"], ["DD", "DD"])
        with (directory / "coverage.csv").open(newline="", encoding="utf-8") as file:
            access = {r["tier"]: r for r in csv.DictReader(file)}
            self.assertEqual((access["1"]["unlocked"], access["1"]["eligible"]), ("2", "2"))
            self.assertEqual(access["2"]["purchased_if_unlocked_pct"], "")
            self.assertEqual(access["3"]["unspent"], "0")
        self.assertEqual(payload["keys"]["1"], ["auto", "F", "W", "K"])
        self.assertEqual(list(payload["cases"]), ["1"])
        self.assertEqual([x[-1] for x in payload["cases"]["1"]], ["DDDD", "DDDD"])
        with (directory / "loadouts.csv").open(newline="", encoding="utf-8") as file:
            first = next(csv.DictReader(file))
            self.assertEqual((first["eligible"], first["seeds"]), ("2", "1"))
            self.assertEqual((float(first["win_pct"]), float(first["score_pct"])), (0., 50.))
            self.assertEqual(first["mean_tier_seconds"], first["mean_seconds"])
        with (directory / "swap_details.csv").open(newline="", encoding="utf-8") as file:
            swaps = [row for row in csv.DictReader(file) if row["mode"] == "all"]
            self.assertEqual([(r["before"], r["after"]) for r in swaps], [("F", "W"), ("F", "K"), ("W", "K")])
            self.assertTrue(all(not r["kept"] and float(r["win_delta_pp"]) == 0 for r in swaps))
        with (directory / "opening_changes.csv").open(newline="", encoding="utf-8") as file:
            changes = list(csv.DictReader(file))
            self.assertEqual({row["metric"] for row in changes}, {"win", "score"})
            self.assertTrue(all(float(row["delta_pp"]) == 0 for row in changes))

    def test_unfinished_races(self):
        # The kill race has no match clock. A simulation ceiling must not
        # silently turn an unfinished duel into an ordinary drawn match.
        args = [sys.executable, LAB.with_name("bot_balance.py"), "--binary", EXE, "--out", "races",
                "--maps", "islands", "--modes", "best", "--sizes", "1", "--seconds", "60",
                "--best-limit", "1", "--jobs", "2", "--arms", "W,F"]
        subprocess.run(args, cwd=self.work, env=self.env, check=True, capture_output=True, timeout=30)
        with gzip.open(self.work / "races/part0000.json.gz", "rt") as file:
            for fixture in json.load(file):
                for outcome in fixture["results"].values():
                    self.assertEqual((outcome["ticks"], outcome["reason"]), (60, "limit"))
        subprocess.run([sys.executable, LAB.with_name("bot_report.py"), "races", "--out", "summary"],
                       env=self.env, cwd=self.work, check=True, capture_output=True, timeout=30)
        page = (self.work / "summary/index.html").read_text(encoding="utf-8")
        payload = json.loads(page.split('<script id="data" type="application/json">')[1].split("</script>")[0])
        self.assertEqual([x[-1] for x in payload["cases"]["1"]], ["UUU", "UUU"])
        with (self.work / "summary/loadouts.csv").open(newline="", encoding="utf-8") as file:
            for row in csv.DictReader(file):
                self.assertEqual(row["unfinished"], row["eligible"])
                self.assertEqual(float(row["win_pct"]), 0.)

    def test_paired_statistics(self):
        sys.path.insert(0, str(LAB.parent))
        self.addCleanup(sys.path.remove, str(LAB.parent))
        from bot_report import Usage, coverage, estimate, interactions, swaps

        # A team can earn the third point before a wizard has bought
        # their second, or run out of time to spend an unlocked point.
        shops = [SimpleNamespace(mode="best", size=1, arena="islands", seed=n, reverse=False,
                                 lead=0, seconds=n) for n in range(3)]
        cases = {1: shops, 2: shops[:1], 3: shops[1:2]}
        access = {r["tier"]: r for r in coverage(cases, {("best", 1, "islands"): {2: 1, 3: 2}})}
        self.assertEqual((access[2]["eligible"], access[2]["skipped"], access[2]["unspent"]), (1, 1, 1))
        self.assertEqual((access[3]["unlocked"], access[3]["purchased_if_unlocked_pct"]), (2, 50.))

        # A player with three casts before the shop and five afterwards
        # made two in the measured interval. Count them as a single user.
        usage = Usage()
        group = ("kills", 3, "FAH")
        start = {"tick": 100, "spells": {"fire_bolt": 3}, "mastery": {}, "staff": {}}
        end = {**start, "spells": {"fire_bolt": 5}}
        usage.record(group, start, end, 100 + 60 * 45)
        usage.record(group, start, start, 100 + 60 * 15)
        result, = usage.rows()
        self.assertEqual((result["used_pct"], result["events"], result["events_per_minute"]), (50, 2, 2))

        # A late shop can occur on just one side of a mirrored fixture.
        # Residual sums by independent seed are 1.6, -1.4 and -0.2.
        rows = [SimpleNamespace(seed=i) for i in [1, 1, 2, 2, 3]]
        change = estimate(rows, [1, 1, -1, 0, 0], comparisons=35)
        self.assertEqual(change["seeds"], 3)
        self.assertAlmostEqual(change["delta_pp"], 20.)
        self.assertAlmostEqual(change["hi_pp"], 20 + 1.959963985 * (1.5 * 4.56) ** .5 * 20, places=5)
        self.assertGreater(change["hi_family_pp"], change["hi_pp"])

        # Keep the co-purchases constant. A draw can change the team
        # score without changing the probability of an outright win.
        keys = ["auto", "FEH", "WEH", "FAH", "WAH"]
        for row, scores in zip(rows, [[0, 1, .5, .5], [0, .5, 1, .5]]):
            row.natural = "FEH"
            row.results = {k: SimpleNamespace(score=v) for k, v in zip(keys[1:], scores)}
        def water(by_core):
            return [r for r in swaps(rows[:2], keys, {}, by_core=by_core)
                    if r["removed"] == "Fire" and r["added"] == "Water"]
        pooled, = water(False)
        self.assertEqual(pooled["legal_pairs"], 2)
        self.assertEqual(pooled["delta_pp"], 25.)
        self.assertEqual(pooled["win_delta_pp"], 0.)
        self.assertNotIn("lo_pp", pooled)  # Only one independent seed.
        self.assertEqual({r["kept"]: r["delta_pp"] for r in water(True)}, {"EH": 75., "AH": -25.})

        # Swapping Fire for Water helped with Earth but hurt with Arcane.
        # All four outcomes belong to the same seed, even with both colors.
        effect, = [r for r in interactions(rows[:2], keys, {}) if r["removed"] == "Fire"]
        self.assertEqual((effect["first"], effect["second"], effect["contexts"]), ("Earth", "Arcane", 1))
        self.assertEqual((effect["score_first_pp"], effect["score_second_pp"]), (75, -25))
        self.assertEqual((effect["win_first_pp"], effect["win_second_pp"]), (50, -50))
        self.assertEqual((effect["win_delta_pp"], effect["score_delta_pp"]), (100, 100))
        self.assertEqual(effect["win_seeds"], 1)
        self.assertFalse(list(interactions(rows[:2], keys[:-1], {})))

    def test_roster_training(self):
        import random
        from collections import Counter
        from unittest.mock import patch
        sys.path.insert(0, str(LAB.parent))
        self.addCleanup(sys.path.remove, str(LAB.parent))
        import bot_rosters as rosters

        base = rosters.catalog_from(LAB.parents[1] / "assets" / "bot_profiles.json")
        members = list(range(len(base)))
        rng = random.Random(573)
        schedule = list(rosters.schedules(1, 1, members, rng))
        self.assertEqual(len(schedule), 12 * len(base))
        self.assertEqual(len({f.seed for f in schedule}), len(schedule))
        for mode in ("castle", "kills", "best"):
            for size in range(1, 5):
                games = [f for f in schedule if len(f.team) == size and f.mode == mode]
                for seat in range(size):
                    self.assertEqual(Counter(f.team[seat] for f in games), Counter(members))

        # Give red a fixed advantage. Playing both colors must cancel it,
        # including for the per-member signal used to breed the next team.
        def host(binary, catalog, fixture, reverse):
            self.assertTrue(all(name.startswith("c") for name in fixture.team))
            return {"winner": "red", "red": {"energy": 150, "kills": 4},
                    "blue": {"energy": 50, "kills": 1}, "reason": "time"}

        pool = rosters.breed(base, base, [], 0, 4, rng)
        with patch.object(rosters, "match", host):
            results = rosters.evaluate(self.work, EXE, 2, schedule, pool, {"start": base})
        self.assertEqual(len(results), 4)
        for row in results:
            self.assertEqual(row["games"], 2 * len(schedule))
            self.assertAlmostEqual(row["fitness"], len(schedule))
            for j in members:
                self.assertAlmostEqual(row[f"member{j}"], 3 * sum(range(1, 5)))
        with patch.object(rosters, "match", side_effect=AssertionError("replayed a saved round")):
            self.assertEqual(rosters.evaluate(self.work, EXE, 1, schedule, pool, {"start": base}), results)
        more = rosters.breed(base, base, results, 1, 4, rng)
        self.assertEqual(len(more), 4)
        self.assertEqual(more[0], base)

    def test_stepped_league(self):
        args = [sys.executable, LAB.with_name("bot_league.py"), "--binary", EXE, "--pairs", "1",
                "--population", "4", "--generations", "2"]
        def run(*extra):
            subprocess.run([*args, *extra], cwd=self.work, env=self.env, check=True, capture_output=True, timeout=90)
        # A tiny catalog keeps the headless check cheap.
        catalog = json.loads((LAB.parents[1] / "assets/bot_profiles.json").read_text())
        (self.work / "one.json").write_text(json.dumps({"balanced": catalog["balanced"]}))
        args.extend(["--profiles", "one.json"])
        run("--out", "parallel", "--jobs", "2")
        (self.work / "parallel/gen002/rankings.json").unlink()
        run("--out", "parallel", "--jobs", "1", "--resume")
        run("--out", "serial", "--jobs", "1")
        for file in ("leaders.json", "gen002/rankings.json", "gen002/fixtures.json"):
            self.assertEqual((self.work / "parallel" / file).read_bytes(), (self.work / "serial" / file).read_bytes())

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
        self.lab("tournament", "league", "--maps", CLASSIC, "--seconds", "180", "--seed", "32",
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
        flags = ["--maps", CLASSIC, "--seconds", "1", "--population", "3", "--opponents", "balanced",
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
        flags = ["--maps", CLASSIC, "--seconds", "40", "--population", "3", "--opponents", "balanced"]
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
