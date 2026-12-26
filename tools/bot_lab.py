#!/usr/bin/env python3
"""Run mirrored Rune Arena tournaments or evolve a profile using the headless host."""

import argparse
from collections import deque
import concurrent.futures
import itertools
import json
import os
from pathlib import Path
import random
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXTRA_TRAITS = dict(arcane=.60, mastery=.65, health=.52, mana=.38, search=.65, contest=.55, channel=.60)
TRAITS = ("aggression", "objective", "control", "retreat", "prediction",
          "reserve", "loot", "dodge", "water", "combo", *EXTRA_TRAITS)


def roster(value):
    names = [name.strip() for name in value.split(",")]
    if "" in names:
        raise argparse.ArgumentTypeError("Use comma-separated names")
    return names


def csv(value):
    names = roster(value)
    if len(set(names)) != len(names):
        raise argparse.ArgumentTypeError("Use comma-separated, distinct entries")
    return names


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    common = argparse.ArgumentParser(add_help=False)
    exe = "rune_arena.exe" if os.name == "nt" else "rune_arena"
    common.add_argument("--binary", type=Path, default=ROOT / "build" / exe)
    common.add_argument("--profiles", type=Path,
                        help="bot catalog (default game assets, or saved catalog with --resume)")
    common.add_argument("--out", type=Path, required=True, help="empty output directory")
    common.add_argument("--maps", type=csv, default=["islands", "twinlane"])
    common.add_argument("--mode", choices=["castle", "kills", "best"], default="castle")
    common.add_argument("--difficulty", choices=["easy", "normal", "hard"], default="normal")
    common.add_argument("--rounds", type=int, default=1, help="seeds per map, both colors per seed")
    common.add_argument("--seconds", type=int, default=300)
    common.add_argument("--target-kills", type=int, default=5)
    common.add_argument("--no-zone", action="store_true")
    common.add_argument("--team-size", type=int, default=1, choices=range(1, 5))
    common.add_argument("--seed", type=int, default=1)
    common.add_argument("--jobs", type=int, default=2, help="concurrent headless processes")
    commands = parser.add_subparsers(dest="command", required=True)
    tournament = commands.add_parser("tournament", parents=[common], help="all pairs, both colors")
    tournament.add_argument("--players", type=csv,
                            help="default all profiles. Use a+b,c+d for mixed teams with --team-size 2")
    evolve = commands.add_parser("evolve", parents=[common], help="elitism, crossover and mutation")
    evolve.add_argument("--base", default="balanced")
    evolve.add_argument("--name", default="evolved", help="new profile name")
    evolve.add_argument("--opponents", type=csv, default=["balanced", "guardian"])
    evolve.add_argument("--partners", type=roster, help="fixed allies, e.g. guardian with --team-size 2")
    evolve.add_argument("--population", type=int, default=8)
    evolve.add_argument("--generations", type=int, default=4)
    evolve.add_argument("--mutation", type=float, default=0.16, help="initial standard deviation")
    evolve.add_argument("--validation-maps", type=csv, help="defaults to training maps with fresh seeds")
    evolve.add_argument("--validation-rounds", type=int, help="fresh seeds per map (default --rounds)")
    evolve.add_argument("--resume", action="store_true", help="continue completed generations in --out")
    args = parser.parse_args()
    args.binary = args.binary.resolve()
    if not args.binary.is_file():
        parser.error(f"Cannot find {args.binary}. Build the game or set --binary")
    if not (1 <= args.jobs <= 128 and 1 <= args.rounds <= 1000 and 1 <= args.seconds <= 7200
            and 1 <= args.target_kills <= 9999 and 0 <= args.seed < 2 ** 32):
        parser.error("Check --jobs (1..128), --rounds (1..1000), --seconds (1..7200), "
                     "--target-kills (1..9999) and --seed (unsigned 32-bit)")
    if args.command == "evolve":
        if args.population < 3 or args.generations < 1 or not 0.001 <= args.mutation <= 1:
            parser.error("Use --population >= 3, --generations >= 1 and --mutation in [0.001,1]")
        if args.partners and len(args.partners) != args.team_size - 1:
            parser.error("Specify one partner per remaining team slot")
        args.validation_maps = args.validation_maps or args.maps
        if args.validation_rounds is None:
            args.validation_rounds = args.rounds
        elif not 1 <= args.validation_rounds <= 1000:
            parser.error("Use --validation-rounds in [1,1000]")
    if not getattr(args, "resume", False) and args.out.exists() and any(args.out.iterdir()):
        parser.error(f"Choose an empty --out directory. {args.out} is already in use")
    return args


def write_json(path, data):
    temporary = path.with_suffix(".tmp")
    temporary.write_text(json.dumps(data, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    temporary.replace(path)


def team(name, size):
    members = name.split("+")
    if len(members) == 1:
        members *= size
    if len(members) != size:
        raise ValueError(f"{name} must have {size} members")
    return ",".join(members)


def play_batch(args, fixture):
    """Use one engine process per map, side assignment and sequence of seeds."""
    catalog, arena, seed, red, blue, rounds = fixture
    command = [str(args.binary), "--headless", "--profiles", str(catalog), "--map", arena,
               "--mode", args.mode, "--difficulty", args.difficulty, "--seconds", str(args.seconds),
               "--target-kills", str(args.target_kills), "--matches", str(rounds), "--seed", str(seed),
               "--red", team(red, args.team_size), "--blue", team(blue, args.team_size)]
    if args.no_zone:
        command.append("--no-zone")
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(f"Engine exited with {result.returncode} on {arena}, {red} vs {blue}. "
                           f"{result.stderr.strip()}")
    matches = json.loads(result.stdout)["matches"]
    if len(matches) != rounds:
        raise RuntimeError("Engine returned an incomplete batch")
    for match in matches:
        match.update(map=arena, red_name=red, blue_name=blue)
    return matches


def play(args, fixtures):
    # Submit a bounded number of batches. Consume in fixture order so results
    # are identical regardless of how quickly individual workers finish.
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        pending = deque()
        for fixture in fixtures:
            pending.append(pool.submit(play_batch, args, fixture))
            if len(pending) >= 2 * args.jobs:
                yield from pending.popleft().result()
        while pending:
            yield from pending.popleft().result()


def paired(catalog, maps, seed, left, right, rounds):
    for i, arena in enumerate(maps):
        start = (seed + i * rounds) % (2 ** 32)
        yield catalog, arena, start, left, right, rounds
        yield catalog, arena, start, right, left, rounds


def new_score(**details):
    return dict(**details, wins=0, draws=0, losses=0, points=0.0, margin=0.0)


def record(row, game, us, mode):
    them = "blue" if us == "red" else "red"
    if game["winner"] == us:
        row["wins"] += 1
        row["points"] += 1
    elif game["winner"] == them:
        row["losses"] += 1
    else:
        row["draws"] += 1
        row["points"] += 0.5
    field = "energy" if mode == "castle" else "kills"
    row["margin"] = round(row["margin"] + game[us][field] - game[them][field], 2)


def rank(row):
    return row["points"], row["margin"]


def record_pairing(pairings, game, side, mode):
    other = "red" if side == "blue" else "blue"
    name, opponent = game[side + "_name"], game[other + "_name"]
    key = game["map"], name, opponent
    if key not in pairings:
        pairings[key] = new_score(arena=game["map"], name=name, opponent=opponent)
    row = pairings[key]
    record(row, game, side, mode)
    if game["winner"] == other:
        field = "energy" if mode == "castle" else "kills"
        ours, theirs = game[side][field], game[other][field]
        gap = round(theirs - ours, 2)
        if "closest" not in row or gap < row["closest"]["gap"]:
            row["closest"] = dict(seed=game["seed"], side=side, ours=ours, theirs=theirs, gap=gap)


def write_report(folder, config, sides, pairings):
    # Only one row per map and ordered pairing is needed, regardless of rounds.
    # Escape '<' so even an unusual local map name cannot close the data element.
    template = (ROOT / "tools" / "tournament.html.in").read_text(encoding="utf-8")
    data = dict(config=config, sides=sides, rows=list(pairings.values()))
    payload = json.dumps(data, allow_nan=False, separators=(",", ":")).replace("<", "\\u003c")
    (folder / "report.html").write_text(template.replace("<!-- standings -->", payload), encoding="utf-8")


def tournament(args, profiles, config):
    names = args.players or list(profiles)
    if len(names) < 2:
        raise ValueError("Select at least two entrants")
    write_json(args.out / "profiles.json", profiles)
    fixtures = (fixture for a, b in itertools.combinations(names, 2)
                for fixture in paired(args.out / "profiles.json", args.maps, args.seed, a, b, args.rounds))
    scores = {name: new_score(name=name) for name in names}
    sides = {arena: dict(red=0, blue=0, draw=0) for arena in args.maps}
    pairings = {}
    # Avoid keeping every player's detailed telemetry alive for a whole league.
    temporary = args.out / "tournament.tmp"
    count = 0
    with temporary.open("w", encoding="utf-8") as output:
        output.write('{"config":' + json.dumps(config) + ',"games":[\n')
        for game in play(args, fixtures):
            for side in ("red", "blue"):
                record(scores[game[side + "_name"]], game, side, args.mode)
                record_pairing(pairings, game, side, args.mode)
            sides[game["map"]][game["winner"]] += 1
            if count:
                output.write(",\n")
            output.write(json.dumps(game, allow_nan=False, separators=(",", ":")))
            count += 1
        standings = sorted(scores.values(), key=rank, reverse=True)
        output.write('\n],"standings":' + json.dumps(standings) + ',"side_results":' + json.dumps(sides) + '}\n')
    temporary.replace(args.out / "tournament.json")
    write_report(args.out, config, sides, pairings)
    width = max(16, max(map(len, names)))
    print(f"{count} matches   W / D / L    points    margin")
    for row in standings:
        print(f"{row['name']:<{width}} {row['wins']:>3}/{row['draws']:>3}/{row['losses']:>3}"
              f" {row['points']:>8.1f} {row['margin']:>10.2f}")
    for arena, totals in sides.items():
        print(f"{arena:<{width}} {totals['red']} red wins, {totals['blue']} blue wins, {totals['draw']} draws")
    print(f"Offline report saved to {args.out / 'report.html'}")


def breed(parents, args, generation):
    # A per-generation seed lets a checkpoint resume without serializing Python's RNG.
    rng = random.Random(f"{args.seed}/{generation}")
    children = [parents[0]]
    sigma = max(0.001, args.mutation / (1 + generation * 0.15))
    while len(children) < args.population:
        a, b = rng.choices(parents, k=2)
        child = {}
        forced = rng.choice(TRAITS)
        for key in TRAITS:
            value = rng.choice((a, b)).get(key, EXTRA_TRAITS.get(key))
            if key == forced or rng.random() < 0.4:
                value += rng.gauss(0, sigma)
            child[key] = round(max(0.0, min(1.0, value)), 5)
        if child not in children:
            children.append(child)
    return children


def evaluate(args, profiles, candidates, validation=False):
    # All candidates see identical opponents, seeds and maps. Validation has
    # a disjoint seed range and is never used for selection or reproduction.
    maps = args.validation_maps if validation else args.maps
    seed = args.seed + (len(args.maps) * args.rounds if validation else 0)
    rounds = args.validation_rounds if validation else args.rounds
    entrant = "+".join([args.name, *args.partners]) if args.partners else args.name
    with tempfile.TemporaryDirectory(prefix="rune-lab-") as work:
        fixtures = []
        for i, traits in enumerate(candidates):
            catalog = Path(work) / f"{i}.json"
            write_json(catalog, {**profiles, args.name: traits})
            for other in args.opponents:
                fixtures.extend(paired(catalog, maps, seed, entrant, other, rounds))
        scores = [new_score(traits=traits) for traits in candidates]
        games_per_candidate = 2 * len(args.opponents) * len(maps) * rounds
        for index, game in enumerate(play(args, fixtures)):
            row = scores[index // games_per_candidate]
            record(row, game, "red" if game["red_name"] == entrant else "blue", args.mode)
        return scores


def evolve(args, profiles, config):
    if args.name in profiles or not re.fullmatch(r"[a-zA-Z0-9_-]{1,18}", args.name):
        raise ValueError("Choose an unused profile name of 1..18 letters, digits, hyphens or underscores")
    base = profiles[args.base]
    if isinstance(base, dict):
        base = {**EXTRA_TRAITS, **base}
    if not isinstance(base, dict) or set(base) != set(TRAITS) or any(
            type(value) not in (float, int) or not 0 <= value <= 1 for value in base.values()):
        raise ValueError(f"Invalid traits for {args.base}")
    checkpoint = args.out / "checkpoint.json"
    if args.resume:
        saved = json.loads(checkpoint.read_text(encoding="utf-8"))
        if saved["config"] != config or saved["profiles"] != profiles:
            raise ValueError("Resume requires the same training settings and profiles. "
                             "Only generations, jobs and validation rounds may change")
        history = saved["history"]
        if args.generations < len(history):
            raise ValueError("Cannot resume to an earlier generation")
    else:
        history = []
    for generation in range(len(history), args.generations):
        parents = [row["traits"] for row in history[-1][:max(2, args.population // 3)]] if history else [base]
        ranked = evaluate(args, profiles, breed(parents, args, generation))
        ranked.sort(key=rank, reverse=True)
        history.append(ranked)
        write_json(checkpoint, dict(config=config, profiles=profiles, history=history))
        top = ranked[0]
        print(f"Generation {generation+1}   {top['wins']}W {top['draws']}D {top['losses']}L"
              f"   margin {top['margin']:+.2f}", flush=True)
    champion = history[-1][0]["traits"]
    baseline, candidate = evaluate(args, profiles, [base, champion], validation=True)
    write_json(args.out / "validation.json", dict(base=baseline, candidate=candidate,
               first_seed=(args.seed + len(args.maps) * args.rounds) % (2 ** 32),
               maps=args.validation_maps, rounds=args.validation_rounds))
    write_json(args.out / "profiles.json", {**profiles, args.name: champion})
    print(f"Validation   {args.base} {rank(baseline)}   {args.name} {rank(candidate)}   (points, margin)")
    if rank(candidate) <= rank(baseline):
        print("The candidate did not beat the baseline on held-out games.")
    print(f"Candidate catalog saved to {args.out / 'profiles.json'}")


def main():
    args = arguments()
    if getattr(args, "resume", False) and args.profiles is None:
        profiles = json.loads((args.out / "checkpoint.json").read_text(encoding="utf-8"))["profiles"]
    else:
        catalog = args.profiles or ROOT / "assets" / "bot_profiles.json"
        profiles = json.loads(catalog.read_text(encoding="utf-8"))
    if not isinstance(profiles, dict) or not profiles:
        raise ValueError("Expected a nonempty object of bot profiles")
    names = (args.players or list(profiles)) if args.command == "tournament" else args.opponents
    requested = [member for name in names for member in team(name, args.team_size).split(",")]
    if args.command == "evolve":
        requested.extend([args.base, *(args.partners or [])])
    for name in requested:
        if name not in profiles:
            raise ValueError(f"Unknown profile {name}")
    config = {k: v for k, v in vars(args).items()
              if k not in ("binary", "profiles", "out", "jobs", "resume", "generations", "validation_rounds")}
    args.out.mkdir(parents=True, exist_ok=True)
    if args.command == "tournament":
        tournament(args, profiles, config)
    else:
        evolve(args, profiles, config)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError) as error:
        sys.exit(f"Bot lab failed ({error})")
