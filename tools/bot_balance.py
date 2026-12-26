#!/usr/bin/env python3
"""Measure castle purchases by changing one bot's choice in a paired match."""

import argparse
from dataclasses import asdict
import gzip
import hashlib
from itertools import combinations, product
import json
from pathlib import Path
import random
import time

from bot_lab import ROOT, csv, write_json
from bot_league import DEFAULT_BINARY, Fixture, TRAIN_MAPS, catalog_from, match, run_ordered, version

KEYS = "FWEAHMK"
CHOICES = list("FWK") + ["".join(c) for size in (2, 3) for c in combinations(KEYS, size)]
MODES = ["castle", "kills", "best"]


def fixtures(config, repeat):
    """Balance seats across profiles, and replay both team colors for every seed."""
    names = list(config["profiles"])
    base = config["seed"]
    for i, (arena, mode, size) in enumerate(product(config["maps"], config["modes"], config["sizes"])):
        seed = base + i * config["pairs"] + repeat
        rng = random.Random(seed)
        first = names[(i + repeat) % len(names)]
        team = (first, *rng.choices(names, k=size - 1))
        rivals = tuple(rng.choices(names, k=size))
        yield Fixture(arena, mode, seed, team, rivals, config["difficulty"],
                      config["best_limit"] if mode == "best" else config["seconds"],
                      config["zone"], config["target_kills"])


def extract(game, reverse):
    us, them = ("blue", "red") if reverse else ("red", "blue")
    bot = next(p for p in game["players"] if p["team"] == us)
    return {
        "score": .5 if game["winner"] == "draw" else int(game["winner"] == us),
        "energy": game[us]["energy"] - game[them]["energy"],
        "kills": game[us]["kills"] - game[them]["kills"],
        "level": game[us]["level"], "ticks": game["ticks"], "reason": game["reason"], "purchases": bot["purchases"],
        "damage": bot["damage"], "taken": bot["damage_taken"], "deaths": bot["deaths"],
        "deposits": bot["deposits"], "personal_kills": bot["kills"], "mana": bot["mana_spent"],
        "equipment": bot["equipment_pickups"], "stuck": bot["stuck_seconds"],
        "charges": bot["charges"], "altar": bot["altar_runes"], "tactics": bot["tactics"],
        "mastery": bot["mastery"], "staff": bot["staff"], "spells": bot["spells"]
    }


def first_shop(game, tier):
    return next((p for p in game["purchases"] if len(p["skills"]) == tier), None)


def check_trial(control, trial, key, seed):
    tier = len(key)
    expected = first_shop(control, tier)
    actual = first_shop(trial, tier)
    if actual != dict(expected, skills=key):
        raise RuntimeError(f"Different eligibility, time, weapon or lead at seed {seed}: {expected} -> {actual}")
    if any(len(p["skills"]) == tier and p["skills"] != key for p in trial["purchases"]):
        raise RuntimeError(f"Unexpected re-equipment at seed {seed} for {key}")
    earlier = lambda g: [p for p in g["purchases"] if p["tick"] < expected["tick"]]
    if earlier(control) != earlier(trial):
        raise RuntimeError(f"Different purchases before tier {tier} on seed {seed}")


def block(binary, catalog, config, repeat, jobs):
    # A conditional intervention only starts when the designated player shops
    # at this tier. A skipped level does not count as a purchase opportunity.
    games = [(f, color) for f in fixtures(config, repeat) for color in (False, True)]
    def play(item):
        i, key = item
        f, color = games[i]
        result = match(binary, catalog, f, color, key)
        return i, key, extract(result, color)

    rows = []
    inputs = []
    for i, _, base in run_ordered(jobs, play, ((i, None) for i in range(len(games)))):
        fixture, reverse = games[i]
        if not first_shop(base, 1):
            raise RuntimeError(f"No opening shop on seed {fixture.seed}")
        rows.append(dict(**asdict(fixture), reverse=reverse, results={"auto": base}))
        for key in config["arms"]:
            if first_shop(base, len(key)):
                inputs.append((i, key))
    for i, key, trial in run_ordered(jobs, play, inputs):
        results = rows[i]["results"]
        check_trial(results["auto"], trial, key, rows[i]["seed"])
        results[key] = trial
    return rows


def read_blocks(folder):
    config = json.loads((folder / "config.json").read_text())
    for repeat in range(config["pairs"]):
        with gzip.open(folder / f"part{repeat:04}.json.gz", "rt", encoding="utf-8") as file:
            yield from json.load(file)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, default=DEFAULT_BINARY)
    parser.add_argument("--profiles", type=Path, default=ROOT / "assets/bot_profiles.json")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--maps", type=csv, default=[*TRAIN_MAPS, "islands_2"])
    parser.add_argument("--modes", type=csv, default=MODES)
    parser.add_argument("--sizes", type=csv, default=["1", "2", "3", "4"])
    parser.add_argument("--arms", type=csv, default=CHOICES, help="F,W,K or canonical subsets of FWEAHMK")
    parser.add_argument("--pairs", type=int, default=1, help="seeds per map/mode/size, both colors")
    parser.add_argument("--difficulty", choices=("easy", "normal", "hard"), default="normal")
    parser.add_argument("--seed", type=int, default=2700000)
    parser.add_argument("--seconds", type=int, default=300)
    parser.add_argument("--best-limit", type=int, default=1200,
                        help="Simulation safety limit in seconds for untimed Best Of only")
    parser.add_argument("--target-kills", type=int, default=5)
    parser.add_argument("--no-zone", action="store_true")
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--resume", action="store_true")
    args = parser.parse_args()
    if min(args.pairs, args.jobs, args.seconds, args.best_limit, args.target_kills) < 1:
        parser.error("Counts must be positive")
    if max(args.seconds, args.best_limit) > 7200 or args.target_kills > 9999:
        parser.error("Maximum duration is 7200 seconds and maximum kill target is 9999")
    if set(args.modes) - set(MODES) or set(args.sizes) - set("1234") or set(args.arms) - set(CHOICES):
        parser.error("Invalid mode, team size or castle purchase")
    if args.seed < 0 or args.seed + len(args.maps)*len(args.modes)*len(args.sizes)*args.pairs > 2**32:
        parser.error("Seed range must fit an unsigned 32-bit integer")
    args.out.mkdir(exist_ok=True, parents=True)
    catalog = args.out / "profiles.json"
    manifest = args.out / "config.json"
    profiles = catalog_from(args.profiles)
    config = dict(profiles=profiles, maps=args.maps, modes=args.modes,
                  sizes=list(map(int, args.sizes)), arms=args.arms, pairs=args.pairs, seed=args.seed,
                  difficulty=args.difficulty, seconds=args.seconds, best_limit=args.best_limit,
                  target_kills=args.target_kills,
                  zone=not args.no_zone, balance=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                  **version(args.binary, args.maps, profiles))
    if args.resume:
        if not manifest.exists() or json.loads(manifest.read_text()) != config:
            parser.error("Resume needs the original parameters, engine and starting profiles")
    elif any(args.out.iterdir()):
        parser.error("Output directory is in use, choose a new one or pass --resume")
    else:
        write_json(manifest, config)
    write_json(catalog, config["profiles"])
    for repeat in range(args.pairs):
        target = args.out / f"part{repeat:04}.json.gz"
        if target.exists():
            continue
        start = time.monotonic()
        rows = block(args.binary, catalog, config, repeat, args.jobs)
        temp = target.with_suffix(".tmp")
        with gzip.open(temp, "wt", encoding="utf-8", compresslevel=2) as file:
            json.dump(rows, file, allow_nan=False, separators=(",", ":"))
        temp.replace(target)
        print(f"Block {repeat+1}/{args.pairs}   {sum(len(r['results']) for r in rows)} matches"
              f"   {len(rows)} controls   {time.monotonic()-start:.1f}s", flush=True)


if __name__ == "__main__":
    main()
