#!/usr/bin/env python3
"""Train the shipped personalities together, then replay finalists on fresh fixtures."""

import argparse
from collections import Counter, deque
from concurrent.futures import ThreadPoolExecutor
from dataclasses import asdict, dataclass
import hashlib
import json
import os
import re
from math import tanh
from pathlib import Path
import random
import subprocess
import time

from bot_lab import EXTRA_TRAITS, ROOT, TRAITS, write_json

DEFAULT_BINARY = ROOT / "build" / ("rune_arena.exe" if os.name == "nt" else "rune_arena")

# Only the defining preferences have bounds. Other traits, including starter
# choice for balanced and tactician, can change throughout the league.
BOUNDS = {
    "guardian": {"objective": (.72, 1), "water": (.58, 1), "aggression": (0, .60)},
    "berserker": {"aggression": (.78, 1), "retreat": (0, .24), "water": (0, .46)},
    "pyromancer": {"water": (0, .35), "combo": (.74, 1), "arcane": (.58, 1)},
    "tactician": {"control": (.68, 1), "arcane": (.58, 1), "combo": (.58, 1)},
    "duelist": {"aggression": (.64, 1), "mastery": (.72, 1), "water": (0, .46)},
    "vanguard": {"objective": (.78, 1), "water": (.52, 1), "reserve": (.1, .6)},
}
TRAIN_MAPS = ("twinlane_grass", "U-turn", "islands", "twinlane")


@dataclass(frozen=True)
class Fixture:
    arena: str
    mode: str
    seed: int
    team: tuple
    rivals: tuple
    difficulty: str = "normal"
    seconds: int = 300
    zone: bool = True
    target: int = 5


def match(binary, catalog, fixture, reverse, loadout=None):
    """The test team is always the first one in a fixture, on either color."""
    red, blue = (fixture.rivals, fixture.team) if reverse else (fixture.team, fixture.rivals)
    command = [str(binary), "--headless", "--profiles", str(catalog), "--map", fixture.arena,
               "--mode", fixture.mode, "--seed", str(fixture.seed), "--red", ",".join(red),
               "--blue", ",".join(blue), "--difficulty", fixture.difficulty,
               "--seconds", str(fixture.seconds), "--target-kills", str(fixture.target)]
    if not fixture.zone:
        command.append("--no-zone")
    if loadout:
        command.extend(["--blue-loadout" if reverse else "--red-loadout", loadout])
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(f"{command} exited {result.returncode} {result.stderr}")
    return json.loads(result.stdout)["matches"][0]


def run_ordered(jobs, worker, inputs):
    """Limit in-flight subprocesses and keep deterministic output order."""
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        pending = deque()
        for item in inputs:
            pending.append(pool.submit(worker, item))
            if len(pending) >= 3 * jobs:
                yield pending.popleft().result()
        while pending:
            yield pending.popleft().result()


def catalog_from(path):
    entries = json.loads(path.read_text())
    if not isinstance(entries, dict) or not entries:
        raise ValueError(f"{path} must contain a nonempty profile catalog")
    for name, old in entries.items():
        if not re.fullmatch(r"[a-zA-Z0-9_-]{1,18}", name) or not isinstance(old, dict):
            raise ValueError(f"Invalid bot profile in {path}")
        profile = {**EXTRA_TRAITS, **old}
        if any(type(v) not in (int, float) or not 0 <= v <= 1 for v in profile.values()):
            raise ValueError(f"Invalid preference in {name}, expected numbers between 0 and 1")
        if set(profile) != set(TRAITS):
            raise ValueError(f"{name} has missing or unrecognized preferences")
        entries[name] = {key: profile[key] for key in TRAITS}
    return entries


def version(binary, maps, profiles):
    """Make resume sensitive to terrain, rules, policy and roster order."""
    digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    files = {"engine": digest(binary), "lab": digest(Path(__file__).with_name("bot_lab.py"))}
    # Include the animation durations used by the headless host as well
    # as loot rolls, geometry and castle progression.
    for name in ("objects", "equipment_profiles", "spell_patterns", "composite_effects", "hit_shapes",
                 "loot_tables", "castle_level_requirements", "sprite_sheet", "sprite_sheet_32x64",
                 "sprite_sheet_96x96", "sprite_sheet_128x128", "128x128_tree_modular/metadata"):
        relative = Path("assets") / (name + ".json")
        files[str(relative)] = digest(relative if relative.is_file() else binary.parent / relative)
    for arena in maps:
        # Match the order of ResolveMap in the headless runner.
        candidates = [Path("assets/maps") / arena, Path("assets/maps") / (arena + ".png"), Path(arena)]
        for path in candidates:
            path = path if path.exists() else binary.parent / path
            if path.is_file():
                files[arena] = digest(path)
                break
            if (path / "exports").is_dir():
                files[arena] = {p.name: digest(p) for p in sorted((path / "exports").glob("*.png"))}
                break
        else:
            raise ValueError(f"Unknown map {arena}")
    return dict(order=list(profiles), files=files, league=digest(Path(__file__)))


def child(name, parents, rng, sigma, explore=False):
    a, b = rng.choices(parents, k=2)
    result = {}
    for key in TRAITS:
        lo, hi = BOUNDS.get(name, {}).get(key, (0, 1))
        value = rng.choice((a[key], b[key], .5 * (a[key] + b[key])))
        if explore or rng.random() < .055:
            value = rng.uniform(lo, hi)
        elif rng.random() < .48:
            value += rng.gauss(0, sigma)
        result[key] = round(max(lo, min(hi, value)), 5)
    return result


def population(name, count, parents, rng, sigma):
    distinct = []
    for p in parents[:max(1, count // 6)]:
        if p not in distinct:
            distinct.append(p)
    while len(distinct) < count:
        candidate = child(name, parents, rng, sigma, explore=len(distinct) >= .85 * count)
        if candidate not in distinct:
            distinct.append(candidate)
    return distinct


def schedules(start, pairs, n, rng, best_limit=1200):
    # Stratify the modes within a generation. Every child plays exactly the
    # same games in both colors. Vary seat as well as team size and allies.
    modes = ["castle", "kills", "best", "castle", "kills", "castle", "best", "castle", "kills"]
    arenas = [TRAIN_MAPS[i % len(TRAIN_MAPS)] for i in range(pairs)]
    rng.shuffle(arenas)
    for i, arena in enumerate(arenas):
        mode = modes[i % len(modes)]
        size = rng.choice((1, 1, 2, 2, 2, 3, 4))
        allies = [f"champ{rng.randrange(n)}" for _ in range(size)]
        allies[rng.randrange(size)] = "candidate"
        if rng.random() < .25:
            allies = ["candidate"] * size
        pool = rng.choice(("base", "champ", "champ", "past", "past", "fire", "water"))
        rivals = [f"{pool}{rng.randrange(n)}" for _ in range(size)]
        skill = rng.choice(("normal",) * 7 + ("hard", "hard", "easy"))
        yield Fixture(arena, mode, start + i, tuple(allies), tuple(rivals), skill,
                      seconds=best_limit if mode == "best" else 300, zone=mode != "kills" or rng.random() >= .18)


def score(game, mode, reverse, name):
    us, them = ("blue", "red") if reverse else ("red", "blue")
    result = .5 if game["winner"] == "draw" else int(game["winner"] == us)
    key, scale = ("energy", 200) if mode == "castle" else ("kills", 3)
    margin = game[us][key] - game[them][key]
    players = [p for p in game["players"] if p["profile"] == name]
    deaths = sum(p["deaths"] for p in players)
    kills = sum(p["kills"] for p in players)
    stuck = sum(p["stuck_seconds"] for p in players) / len(players)
    # Wins dominate. Favor decisive margins on the actual mode objective.
    # Small tiebreakers discourage feeding or learning to loiter in safety.
    value = (.74 * result + .22 * (.5 + .5 * tanh(margin / scale))
             + .04 * (.5 + .5 * tanh((kills - deaths) / (3 * len(players))))
             - .04 * min(1, stuck / 15))
    return Counter(fitness=value, score=result, games=1, wins=int(result == 1),
                   draws=int(result == .5), stuck=stuck, **{mode: result, mode + "_n": 1})


def evaluate(binary, catalog, jobs, fixtures, identities):
    def play(item):
        identity, fixture, reverse = item
        game = match(binary, catalog, fixture, reverse)
        return identity, score(game, fixture.mode, reverse, identity)

    def inputs(batch):
        for fixture in batch:
            for identity in identities:
                team = tuple(identity if p == "candidate" else p for p in fixture.team)
                filled = Fixture(**{**vars(fixture), "team": team})
                yield identity, filled, False
                yield identity, filled, True
    # Keep both colors of a fixture together. A long selection pass can
    # resume without replaying every candidate from the beginning.
    totals = {key: Counter() for key in identities}
    for start in range(0, len(fixtures), 8):
        path = catalog.parent / f"part{start:04}.json"
        if path.exists():
            chunk = json.loads(path.read_text())
        else:
            chunk = {key: Counter() for key in identities}
            for key, metrics in run_ordered(jobs, play, inputs(fixtures[start:start+8])):
                chunk[key].update(metrics)
            write_json(path, chunk)
        for key in identities:
            totals[key].update(chunk[key])
    return totals


def opponents(initial, history, rng):
    entries = {}
    for i, (name, first) in enumerate(initial.items()):
        entries[f"base{i}"] = first
        entries[f"champ{i}"] = history[-1][name]
        entries[f"past{i}"] = rng.choice(history)[name]
        entries[f"fire{i}"] = dict(first, water=0)
        entries[f"water{i}"] = dict(first, water=1)
    return entries


def train(args, initial):
    history = [initial]
    parents = {key: [p] for key, p in initial.items()}
    for gen in range(args.generations):
        out = args.out / f"gen{gen+1:03}"
        out.mkdir(exist_ok=True)
        checkpoint = out / "rankings.json"
        if checkpoint.exists():
            rankings = json.loads(checkpoint.read_text())
        else:
            t = time.monotonic()
            rng = random.Random((args.seed << 20) + gen)
            fixtures = list(schedules(args.seed + gen * args.pairs, args.pairs, len(initial), rng, args.best_limit))
            write_json(out / "fixtures.json", [asdict(f) for f in fixtures])
            catalog = opponents(initial, history, rng)
            sigma = .205 - .115 * gen / max(1, args.generations - 1)
            ids = {}
            for i, (name, pool) in enumerate(parents.items()):
                for j, traits in enumerate(population(name, args.population, pool, rng, sigma)):
                    code = f"p{i}_{j}"
                    ids[code] = name
                    catalog[code] = traits
            write_json(out / "profiles.json", catalog)
            totals = evaluate(args.binary, out / "profiles.json", args.jobs, fixtures, ids)
            rankings = {name: [] for name in initial}
            for code, name in ids.items():
                rankings[name].append(dict(traits=catalog[code], **totals[code]))
            for players in rankings.values():
                players.sort(key=lambda r: r["fitness"], reverse=True)
            write_json(checkpoint, rankings)
            summary = " ".join(f"{key} {rows[0]['score']/rows[0]['games']:.2f}"
                               for key, rows in rankings.items())
            print(f"Generation {gen+1} {len(ids)*args.pairs*2} games in {time.monotonic()-t:.1f}s"
                  f"  training leaders  {summary}", flush=True)
        parents = {key: [p["traits"] for p in rows[:max(2, args.population // 3)]]
                   for key, rows in rankings.items()}
        history.append({key: pool[0] for key, pool in parents.items()})
        write_json(out / "leaders.json", history[-1])
    write_json(args.out / "leaders.json", history[-1])


def select(args, initial):
    """Re-test a distinct set of generation winners against a common league."""
    history = [initial]
    archive = {name: [] for name in initial}
    for path in sorted(args.select.glob("gen*/rankings.json")):
        rows = json.loads(path.read_text())
        history.append({key: rows[key][0]["traits"] for key in initial})
        for name in initial:
            for entry in rows[name][:3]:
                archive[name].append(entry["traits"])
    if len(history) == 1:
        raise ValueError(f"No completed generations in {args.select}")
    rng = random.Random(args.seed)
    fixtures = list(schedules(args.seed, args.pairs, len(initial), rng, args.best_limit))
    write_json(args.out / "fixtures.json", [asdict(f) for f in fixtures])
    catalog = opponents(initial, history, rng)
    ids = {}
    for i, name in enumerate(initial):
        # Preserve early winners too, since the latest generation might have
        # had unusually easy games. Always include the starting parameters.
        finalists = [initial[name]]
        for rank in range(3):
            winners = archive[name][rank::3]
            stride = (len(winners) - 1) / max(1, args.population - 2)
            for j in reversed(range(args.population - 1)):
                p = winners[round(j * stride)]
                if len(finalists) < args.population and p not in finalists:
                    finalists.append(p)
        for k, traits in enumerate(finalists):
            code = f"p{i}_{k}"
            ids[code] = name
            catalog[code] = traits
    write_json(args.out / "profiles.json", catalog)
    totals = evaluate(args.binary, args.out / "profiles.json", args.jobs, fixtures, ids)
    scores = {}
    chosen = {}
    for name in initial:
        scores[name] = {key: totals[key] for key in ids if ids[key] == name}
        best = max(scores[name], key=lambda k: totals[k]["fitness"])
        chosen[name] = catalog[best]
        print(f"{name} chose {best}", " ".join(
            f"{key}={t['score']/t['games']:.3f}" for key, t in scores[name].items()))
    write_json(args.out / "scores.json", scores)
    write_json(args.out / "selected.json", chosen)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, default=DEFAULT_BINARY)
    parser.add_argument("--profiles", type=Path, default=ROOT / "assets/bot_profiles.json")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--seed", type=int, default=1347500)
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--population", type=int, default=14)
    parser.add_argument("--generations", type=int, default=6)
    parser.add_argument("--pairs", type=int, default=10)
    parser.add_argument("--best-limit", type=int, default=1200,
                        help="Simulation cap for the untimed race to a kill target")
    parser.add_argument("--resume", action="store_true")
    parser.add_argument("--select", type=Path, help="evaluate archived finalists from this league, including the seed")
    args = parser.parse_args()
    if min(args.jobs, args.generations, args.pairs) <= 0 or args.population < 4:
        parser.error("Use positive counts and at least four candidates per personality")
    if not 1 <= args.best_limit <= 7200:
        parser.error("Use a Best Of limit of 1 to 7200 seconds")
    if args.seed < 0 or args.seed + args.generations * args.pairs >= 2 ** 32:
        parser.error("Seed range must fit an unsigned 32-bit integer")
    args.out.mkdir(exist_ok=True, parents=True)
    initial = catalog_from(args.profiles)
    config = dict(initial=initial, population=args.population, generations=args.generations,
                  pairs=args.pairs, seed=args.seed, best_limit=args.best_limit, **version(args.binary, TRAIN_MAPS, initial))
    if args.select:
        config["archive"] = {p.parent.name: hashlib.sha256(p.read_bytes()).hexdigest()
                             for p in sorted(args.select.glob("gen*/rankings.json"))}
    manifest = args.out / "config.json"
    if args.resume:
        if not manifest.exists() or json.loads(manifest.read_text()) != config:
            parser.error("Resume needs the original parameters, engine and starting profiles")
    elif any(args.out.iterdir()):
        parser.error("Output directory is in use, choose a new one or pass --resume")
    else:
        write_json(manifest, config)
    if args.select:
        select(args, initial)
    else:
        train(args, initial)


if __name__ == "__main__":
    main()
