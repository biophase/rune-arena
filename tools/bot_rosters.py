#!/usr/bin/env python3
"""Optimize complete bot catalogs together, then play the finalists on new schedules."""

import argparse
from collections import Counter
from dataclasses import asdict
import hashlib
import itertools
import json
from math import tanh
from pathlib import Path
import random
import time

from bot_lab import write_json
from bot_league import DEFAULT_BINARY, TRAIN_MAPS, Fixture, catalog_from, child, match, run_ordered, version


def schedules(seed, blocks, names, rng):
    """Rotate a shuffled roster so every role plays equally often at every team size."""
    i = 0
    for _ in range(blocks):
        for size, mode in itertools.product(range(1, 5), ("castle", "kills", "best")):
            order = rng.sample(names, len(names))
            opponents = order if rng.random() < .7 else rng.sample(names, len(names))
            maps = list(TRAIN_MAPS)
            rng.shuffle(maps)
            for start in range(len(names)):
                slots = [(start + j) % len(names) for j in range(size)]
                # Most rounds face a complete historical opponent. Mixed
                # rounds also test a different partner distribution.
                team = tuple(order[j] for j in slots)
                rival = rng.choice(("start", "start", "alt", "best", "best", "past", "mix"))
                rivals = tuple((rng.choice(("start", "alt", "past", "best")) if rival == "mix" else rival)
                               + str(opponents[j]) for j in slots)
                difficulty = rng.choice(("normal",) * 8 + ("easy", "hard"))
                yield Fixture(maps[start % len(maps)], mode, seed + i, team, rivals, difficulty,
                              seconds=1200 if mode == "best" else 300, zone=mode != "kills" or rng.random() >= .18)
                i += 1


def outcome(game, mode, reverse):
    us, them = ("blue", "red") if reverse else ("red", "blue")
    result = .5 if game["winner"] == "draw" else float(game["winner"] == us)
    field, scale = ("energy", 200) if mode == "castle" else ("kills", 3)
    margin = game[us][field] - game[them][field]
    # The entire roster receives the same reward. Personal kills, assists
    # and deposits could favor a player who takes over a teammate's job.
    return result, .84 * result + .16 * (.5 + .5 * tanh(margin / scale))


def evaluate(folder, binary, jobs, fixtures, population, opponents):
    catalog = {tag + str(j): traits for tag, team in opponents.items()
               for j, traits in enumerate(team.values())}
    catalog.update({f"c{i}_{j}": traits for i, team in enumerate(population)
                    for j, traits in enumerate(team.values())})
    write_json(folder / "profiles.json", catalog)
    write_json(folder / "fixtures.json", [asdict(f) for f in fixtures])

    def play(task):
        i, fixture, reverse = task
        f = Fixture(**{**vars(fixture), "team": tuple(f"c{i}_{j}" for j in fixture.team)})
        game = match(binary, folder / "profiles.json", f, reverse)
        win, reward = outcome(game, f.mode, reverse)
        return i, fixture, win, reward, game["reason"] == "limit"

    scores = [Counter() for _ in population]
    for start in range(0, len(fixtures), 32):
        file = folder / f"part{start:05}.json"
        if not file.exists():
            totals = [Counter() for _ in population]
            tasks = itertools.product(range(len(population)), fixtures[start:start+32], (False, True))
            for i, f, win, reward, capped in run_ordered(jobs, play, tasks):
                totals[i].update(games=1, score=win, fitness=reward, wins=int(win == 1), draws=int(win == .5),
                                 unfinished=int(capped), **{f.mode: win, f"size_{len(f.team)}": win})
                for member in f.team:
                    totals[i][f"member{member}"] += reward
            write_json(file, totals)
        for i, result in enumerate(json.loads(file.read_text())):
            scores[i].update(result)
    return sorted((dict(i=i, profiles=candidate, **scores[i]) for i, candidate in enumerate(population)),
                  key=lambda row: row["fitness"], reverse=True)


def distinct(entries):
    keep = []
    for row in entries:
        if row not in keep:
            keep.append(row)
    return keep


def breed(initial, alternate, last, generation, count, rng):
    """Breed both good teams and roles that helped across different teams."""
    elite = [row["profiles"] for row in last[:max(3, count // 4)]]
    parents = distinct(elite + [initial, alternate])
    keep = distinct([initial, alternate, *elite[:max(1, count // 8)]])
    # Each role starts exactly the same number of games in this schedule.
    specialists = {}
    for j, name in enumerate(initial):
        rank = sorted(last, key=lambda row: row[f"member{j}"], reverse=True)
        specialists[name] = distinct([row["profiles"][name] for row in rank[:max(2, count // 5)]]
                                     + [p[name] for p in parents[:2]])
    sigma = max(.045, .15 * .94**generation)
    while len(keep) < count:
        team = dict(rng.choice(parents))
        # Keep combinations that worked. Resample whole roles first, then
        # mutate a subset so a strong role can survive many generations.
        for name in initial:
            if rng.random() < .42:
                team[name] = rng.choice(specialists[name])
        for name in rng.sample(list(initial), rng.randint(1, min(len(initial), 4))):
            pool = [team[name]] if rng.random() < .6 else specialists[name]
            team[name] = child(name, pool, rng, sigma)
        if team not in keep:
            keep.append(team)
    return keep[:count]


def finalists(initial, alt, archive, count):
    """Give early and late winners a common test, including both starting catalogs."""
    candidates = [initial, alt]
    slots = max(1, count - len(distinct(candidates)))
    # If successive winners are identical, fill from other high finishers.
    picks = [round((len(archive)-1) * (1 - i / max(1, slots - 1))) for i in range(slots)]
    candidates.extend(archive[i][0]["profiles"] for i in picks)
    candidates.extend(row["profiles"] for rank in zip(*reversed(archive)) for row in rank)
    return distinct(candidates)[:count]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, default=DEFAULT_BINARY)
    parser.add_argument("--profiles", type=Path, required=True)
    parser.add_argument("--alternate", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--select", type=Path, help="Compare champions from a completed roster run")
    parser.add_argument("--seed", type=int, default=3500000)
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--generations", type=int, default=6)
    parser.add_argument("--population", type=int, default=10)
    parser.add_argument("--blocks", type=int, default=1, help="Each block plays 24 matches per role and candidate")
    parser.add_argument("--resume", action="store_true")
    args = parser.parse_args()
    base, alt = catalog_from(args.profiles), catalog_from(args.alternate)
    if list(base) != list(alt) or len(base) < 4:
        parser.error("Use matching catalogs in the same order with at least four profiles")
    if min(args.jobs, args.blocks, args.generations) < 1 or args.population < 4:
        parser.error("Use positive counts and a population of at least four")
    games = 12 * args.blocks * len(base)
    steps = 1 if args.select else args.generations
    if args.seed < 0 or args.seed + games * steps > 2**32:
        parser.error("Seed range must fit unsigned 32-bit integers")
    spec = dict(seed=args.seed, blocks=args.blocks, generations=steps, population=args.population, initial=base,
                alternate=alt, program=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                **version(args.binary, TRAIN_MAPS, base))
    history = []
    if args.select:
        files = sorted(args.select.glob("gen*/rankings.json"))
        if not files:
            parser.error("No completed generations in the selection archive")
        spec["archive"] = {p.parent.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in files}
        history = [json.loads(p.read_bytes()) for p in files]
        if any(list(g[0]["profiles"]) != list(base) for g in history):
            parser.error("Roster order has changed since training")
    args.out.mkdir(exist_ok=True, parents=True)
    manifest = args.out / "config.json"
    if args.resume:
        if not manifest.exists() or spec != json.loads(manifest.read_text()):
            parser.error("Parameters, engine or training data have changed")
    elif any(args.out.iterdir()):
        parser.error("Use a new folder or --resume")
    else:
        write_json(manifest, spec)
    for step in range(steps):
        folder = args.out if args.select else args.out / f"gen{step+1:03}"
        folder.mkdir(exist_ok=True)
        result = folder / "rankings.json"
        if not result.exists():
            start = time.monotonic()
            seed = args.seed + step * games
            rng = random.Random(seed)
            schedule = list(schedules(seed, args.blocks, list(range(len(base))), rng))
            opponents = dict(start=base, alt=alt, best=history[-1][0]["profiles"] if history else base,
                             past=rng.choice(history)[0]["profiles"] if history else alt)
            if args.select:
                pool = finalists(base, alt, history, args.population)
            else:
                pool = breed(base, alt, history[-1] if history else [], step, args.population, rng)
            ranking = evaluate(folder, args.binary, args.jobs, schedule, pool, opponents)
            write_json(result, ranking)
            print(f"{folder.name}   {len(pool)*len(schedule)*2:,} games   {time.monotonic()-start:.1f}s"
                  f"   starting and top scores {next(r['score'] for r in ranking if r['i']==0)/len(schedule)/2:.3f}"
                  f"   {ranking[0]['score']/len(schedule)/2:.3f}", flush=True)
        history.append(json.loads(result.read_text()))
        write_json(folder / "selected.json", history[-1][0]["profiles"])
    if not args.select:
        write_json(args.out / "leaders.json", history[-1][0]["profiles"])


if __name__ == "__main__":
    main()
