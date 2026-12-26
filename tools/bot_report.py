#!/usr/bin/env python3
"""Turn paired castle trials into an offline explorer and spreadsheet tables."""

import argparse
from base64 import b64encode
from collections import Counter, defaultdict
import csv
from itertools import combinations
import json
from math import sqrt
from pathlib import Path
from statistics import median, NormalDist
from typing import NamedTuple

from bot_balance import CHOICES, KEYS, check_trial, first_shop, read_blocks
from bot_lab import ROOT

SKILLS = dict(zip(KEYS, ("Fire", "Water", "Earth", "Arcane", "Health", "Mana", "Mastery")))
SPECIAL = {"sword_item", "hammer_item", "tide_hook_item"}
TICK_RATE = 60


def label(key):
    return "Adaptive" if key == "auto" else " + ".join(SKILLS[c] for c in key)


def canonical(keys):
    return "".join(c for c in KEYS if c in keys)


class Outcome(NamedTuple):
    score: float
    margin: float
    kills: int
    deaths: int
    damage: int
    deposits: int
    seconds: float
    specials: int
    orbs: int
    spells: int
    # From purchase to the next tier's first actual purchase or match end.
    tier_seconds: float
    tier_damage: int
    tier_taken: int
    tier_kills: int
    tier_deaths: int
    tier_deposits: int
    tier_bolts: int
    tier_waves: int
    tier_specials: int
    tier_orbs: int
    reached_next: bool
    capped: bool


class Usage:
    """Count what the chosen wizard actually did between purchases."""
    def __init__(self):
        self.samples = Counter()
        self.ticks = Counter()
        self.events = Counter()
        self.users = Counter()

    def record(self, group, start, end, stop_tick):
        self.samples[group] += 1
        self.ticks[group] += stop_tick - start["tick"]
        for source in ("spells", "mastery", "staff"):
            for action, total in end[source].items():
                count = total - start[source].get(action, 0)
                if count:
                    key = (group, source, action)
                    self.events[key] += count
                    self.users[key] += 1

    def rows(self):
        actions = sorted({(s, a) for _, s, a in self.events})
        for group, n in sorted(self.samples.items()):
            mode, tier, choice = group
            minutes = self.ticks[group] / TICK_RATE / 60
            for source, action in actions:
                key = (group, source, action)
                hits, uses = self.events[key], self.users[key]
                yield dict(mode=mode, tier=tier, choice=choice, skills=label(choice), source=source,
                           action=action, eligible=n, minutes=minutes, games_used=uses, events=hits,
                           used_pct=100 * uses / n, events_per_minute=hits / minutes if minutes else None)


def outcome(result, shop, mode, usage=None, choice=None):
    # The control and all interventions share exactly this pre-purchase state.
    def uses(field, keys, end=result):
        return sum(end[field].get(k, 0) - shop[field].get(k, 0) for k in keys)

    next_shop = next((p for p in result["purchases"] if len(p["skills"]) > len(shop["skills"])), None)
    end = next_shop or result
    kills = next_shop["kills"] if next_shop else result["personal_kills"]
    tick = next_shop["tick"] if next_shop else result["ticks"]
    if usage is not None:
        usage.record((mode, len(shop["skills"]), choice), shop, end, tick)
    specials = ("dash", "wide", "reel", "heavy")
    orbs = ("fire", "water", "earth", "arcane")
    return Outcome(result["score"], result["energy" if mode == "castle" else "kills"],
                   result["personal_kills"] - shop["kills"], result["deaths"] - shop["deaths"],
                   result["damage"] - shop["damage"], result["deposits"] - shop["deposits"],
                   (result["ticks"] - shop["tick"]) / TICK_RATE,
                   uses("mastery", specials), uses("staff", orbs), uses("spells", result["spells"]),
                   (tick - shop["tick"]) / TICK_RATE, end["damage"] - shop["damage"], end["taken"] - shop["taken"],
                   kills - shop["kills"], end["deaths"] - shop["deaths"], end["deposits"] - shop["deposits"],
                   uses("spells", ("fire_bolt",), end), uses("spells", ("ice_wave",), end),
                   uses("mastery", specials, end), uses("staff", orbs, end), next_shop is not None, result.get("reason") == "limit")


class Case(NamedTuple):
    seed: int
    reverse: bool
    mode: str
    size: int
    arena: str
    player: str
    opener: str
    natural: str
    weapon: str
    seconds: float
    lead: float
    prior: str
    results: dict

    def compact(self, keys):
        return [*self[:-1], "".join("U" if self.results[k].capped else "LDW"[int(2 * self.results[k].score)]
                                    for k in keys)]


def collect(folder, config, usage=None):
    keys = {tier: ["auto", *(k for k in CHOICES if len(k) == tier and k in config["arms"])]
            for tier in (1, 2, 3)}
    cases = defaultdict(list)
    simulations = 0
    castle_levels = defaultdict(Counter)
    seen = set()
    for trial in read_blocks(folder):
        mode, seed, reverse = trial["mode"], trial["seed"], trial["reverse"]
        if (seed, reverse) in seen:
            raise ValueError(f"Duplicated fixture {seed} on side {reverse}")
        seen.add((seed, reverse))
        games = trial["results"]
        simulations += len(games)
        auto = games["auto"]
        size = len(trial["team"])
        castle_levels[mode, size, trial["arena"]][auto["level"]] += 1
        for tier, arms in keys.items():
            shop = first_shop(auto, tier)
            if not shop:
                if tier == 1 or any(k in games for k in arms[1:]):
                    raise ValueError(f"Eligibility mismatch at seed {seed}, tier {tier}")
                continue
            for key in arms[1:]:
                check_trial(auto, games[key], key, seed)
            results = {key: outcome(games[key], shop, mode, usage, key) for key in arms}
            # At the opening shop, the bot's *natural* preference is fixed
            # before the intervention. Do not select by a subsequent purchase.
            # Keep the actual build at the door, including re-equips and
            # skipped tiers. Conditioning on the bot's next shop would use
            # information that the intervention itself can change.
            prior = next((p["skills"] for p in reversed(auto["purchases"]) if p["tick"] < shop["tick"]), "")
            cases[tier].append(Case(seed, reverse, mode, size, trial["arena"], trial["team"][0],
                                    first_shop(auto, 1)["skills"], shop["skills"], shop["weapon"],
                                    round(shop["tick"] / TICK_RATE, 2),
                                    shop["energy_lead" if mode == "castle" else "kill_lead"], prior, results))
    if len(seen) != 2 * config["pairs"] * len(config["maps"]) * len(config["modes"]) * len(config["sizes"]):
        raise ValueError("Incomplete trial output")
    return cases, keys, castle_levels, simulations


def estimate(rows, changes, comparisons=1):
    """Mean paired change in points and two-sided 95% normal intervals.

    Either side alone can reach the late shop. Keep each eligible decision
    equally weighted, clustering the residual sum of both sides by seed.
    """
    n = len(rows)
    mean = sum(changes) / n
    residuals = defaultdict(float)
    for row, value in zip(rows, changes):
        residuals[row.seed] += value - mean
    g = len(residuals)
    result = dict(delta_pp=100 * mean, seeds=g)
    if g < 2:
        return result
    se = sqrt(g / (g - 1) * sum(v * v for v in residuals.values())) / n
    if se < 1e-12:
        return result
    for family, suffix in ((1, ""), (comparisons, "_family")):
        error = NormalDist().inv_cdf(1 - .025 / family) * se
        result["lo" + suffix + "_pp"] = 100 * (mean - error)
        result["hi" + suffix + "_pp"] = 100 * (mean + error)
    return result


def subgroups(rows):
    yield {"mode": "all"}, rows
    groups = defaultdict(list)
    for c in rows:
        weapon = "compatible" if c.weapon in SPECIAL else "staff" if c.weapon else "unarmed"
        lead = "ahead" if c.lead > 0 else "behind" if c.lead < 0 else "tied"
        groups[c.mode, "", ""].append(c)
        groups[c.mode, "size", c.size].append(c)
        groups[c.mode, "map", c.arena].append(c)
        groups[c.mode, "personality", c.player].append(c)
        if len(c.natural) == 3:
            groups[c.mode, "prior", c.prior].append(c)
        if len(c.natural) >= 2:
            groups[c.mode, "starter", c.opener].append(c)
            groups[c.mode, "weapon", weapon].append(c)
            groups[c.mode, "position", lead].append(c)
            clock = "under_120s" if c.seconds < 120 else "120_to_240s" if c.seconds < 240 else "240s_plus"
            groups[c.mode, "clock", clock].append(c)
            if abs(c.lead) <= (100 if c.mode == "castle" else 1):
                groups[c.mode, "situation", "close"].append(c)
    for (mode, dimension, value), group in groups.items():
        yield dict(mode=mode, **({dimension: value} if dimension else {})), group


def choices(rows, keys, group):
    n = len(rows)
    counts = Counter(c.natural for c in rows)
    # Natural picks are observational and may reflect a lead earned before shopping.
    observed = Counter(c.natural for c in rows if c.results["auto"].score == 1)
    # A mixed-mode margin would add energy to kills. Leave it empty.
    metrics = [k for k in Outcome._fields[1:-1] if group["mode"] != "all" or k != "margin"]
    for key in keys:
        observations = [c.results[key] for c in rows]
        wdl = Counter(o.score for o in observations)
        changes = [o.score - c.results["auto"].score for c, o in zip(rows, observations)]
        wins = [int(o.score == 1) - int(c.results["auto"].score == 1) for c, o in zip(rows, observations)]
        comparisons = max(1, len(keys) - 1)
        yield dict(**group, tier=len(rows[0].natural), choice=key, skills=label(key),
                   natural_picks=counts[key] if key != "auto" else n,
                   observed_win_pct=100 * observed[key] / counts[key] if counts[key] else None,
                   eligible=n, wins=wdl[1], draws=wdl[.5], losses=wdl[0], win_pct=100 * wdl[1] / n,
                   unfinished=sum(o.capped for o in observations),
                   score_pct=100 * (wdl[1] + wdl[.5] / 2) / n, better=sum(d > 0 for d in changes),
                   worse=sum(d < 0 for d in changes), **estimate(rows, changes, comparisons),
                   **{"win_" + k: v for k, v in estimate(rows, wins, comparisons).items() if k != "seeds"},
                   **{"mean_" + k: sum(getattr(o, k) for o in observations) / n for k in metrics},
                   used_special_pct=100 * sum(o.specials > 0 for o in observations) / n)


def has_rune(key):
    return any(k in key for k in "FWEA")


def swaps(rows, keys, group, *, by_core=False):
    # Compare changing just one point. Average the common remaining skills
    # inside each case BEFORE computing the error, since they share a match.
    tier = len(rows[0].natural)
    # Adjust for every possible one-point comparison at the selected tier.
    comparisons = sum(len(set(x) - set(y)) == 1 for x, y in combinations(keys[1:], 2)) if by_core else 21
    for a, b in combinations(KEYS, 2):
        pairs = []
        for core in combinations([k for k in KEYS if k not in (a, b)], tier - 1):
            left, right = canonical((*core, a)), canonical((*core, b))
            if left in keys and right in keys:
                pairs.append((left, right))
        if not pairs:
            continue
        valid = [(left, right) for left, right in pairs if has_rune(left) and has_rune(right)]
        if by_core:
            # E.g. Fire vs Water with Earth and Health held fixed. This
            # distinguishes a combination's value from its pooled average.
            contexts = [(canonical(set(x) & set(y)), [(x, y)]) for x, y in pairs]
        else:
            contexts = [("all", pairs)]
            if valid and valid != pairs:
                contexts.append(("both_have_runes", valid))
        for kind, options in contexts:
            differences = [sum(c.results[y].score - c.results[x].score for x, y in options) / len(options)
                           for c in rows]
            wins = [sum((c.results[y].score == 1) - (c.results[x].score == 1) for x, y in options) / len(options)
                    for c in rows]
            if by_core:
                left, right = options[0]
                context = dict(kept=kind, before=left, after=right,
                               before_win_pct=100 * sum(c.results[left].score == 1 for c in rows) / len(rows),
                               after_win_pct=100 * sum(c.results[right].score == 1 for c in rows) / len(rows))
            else:
                context = dict(context=kind, legal_pairs=len(options))
            yield dict(**group, tier=tier, removed=SKILLS[a], added=SKILLS[b], **context,
                       eligible=len(rows), **estimate(rows, differences, comparisons),
                       **{"win_" + k: v for k, v in estimate(rows, wins, comparisons).items() if k != "seeds"})


def interactions(rows, keys, group):
    """Does the value of the same swap change with the rune kept beside it?"""
    tier = len(rows[0].natural)
    if tier < 2:
        return
    # Six pairs of held runes, each with ten distinct pairs of alternatives.
    # Require all four builds, including an identical third skill if present.
    for left, right in combinations("FWEA", 2):
        for a, b in combinations([k for k in KEYS if k not in (left, right)], 2):
            options = []
            for extra in combinations([k for k in KEYS if k not in (left, right, a, b)], tier - 2):
                builds = tuple(canonical((*extra, k, v)) for k in (left, right) for v in (a, b))
                if all(build in keys for build in builds):
                    options.append(builds)
            if not options:
                continue
            result = dict(**group, tier=tier, removed=SKILLS[a], added=SKILLS[b],
                          first=SKILLS[left], second=SKILLS[right], contexts=len(options), eligible=len(rows))
            for metric in ("score", "win"):
                changes = []
                first = second = 0
                for c in rows:
                    x = y = 0
                    for p, q, r, s in options:
                        if metric == "win":
                            x += (c.results[q].score == 1) - (c.results[p].score == 1)
                            y += (c.results[s].score == 1) - (c.results[r].score == 1)
                        else:
                            x += c.results[q].score - c.results[p].score
                            y += c.results[s].score - c.results[r].score
                    first += x
                    second += y
                    changes.append((x - y) / len(options))
                scale = 100 / (len(options) * len(rows))
                result[metric + "_first_pp"] = first * scale
                result[metric + "_second_pp"] = second * scale
                result.update({metric + "_" + k: v for k, v in estimate(rows, changes, 60).items()})
            yield result


def write_table(path, rows):
    entries = list(rows)
    if not entries:
        return
    columns = dict.fromkeys(k for row in entries for k in row)
    with path.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, columns)
        writer.writeheader()
        for row in entries:
            writer.writerow({k: round(v, 5) if isinstance(v, float) else v for k, v in row.items()})


def coverage(cases, castle_levels):
    """Separate an available point from a player getting to use it."""
    for (mode, size, arena), levels in castle_levels.items():
        total = sum(levels.values())
        later = set()
        for tier in (3, 2, 1):
            unlocked = sum(n for level, n in levels.items() if level >= tier)
            rows = [c for c in cases.get(tier, ()) if (c.mode, c.size, c.arena) == (mode, size, arena)]
            purchased = {(c.seed, c.reverse) for c in rows}
            skipped = len(later - purchased)
            later.update(purchased)
            yield dict(mode=mode, size=size, map=arena, tier=tier, controls=total,
                       unlocked=unlocked, unlocked_pct=100 * unlocked / total, eligible=len(rows),
                       skipped=skipped, unspent=unlocked - len(rows) - skipped,
                       purchased_if_unlocked_pct=100 * len(rows) / unlocked if unlocked else None,
                       reached_pct=100 * len(rows) / total,
                       median_shop_s=median(c.seconds for c in rows) if rows else None,
                       ahead=sum(c.lead > 0 for c in rows), tied=sum(c.lead == 0 for c in rows),
                       behind=sum(c.lead < 0 for c in rows))


def reference_cases(folder, config, cases):
    """Only the executable and requested arms may differ between the runs."""
    other = json.loads((folder / "config.json").read_text())
    for key in ("seed", "pairs", "maps", "modes", "sizes", "difficulty", "seconds", "zone", "target_kills",
                "profiles", "order", "balance", "league"):
        if config[key] != other[key]:
            raise ValueError(f"Opening reference differs in {key}")
    if other.get("best_limit", other["seconds"]) != config.get("best_limit", config["seconds"]):
        raise ValueError("Opening reference differs in best_limit")
    if any(not {"F", "W"}.issubset(c["arms"]) for c in (config, other)):
        raise ValueError("Both runs need the Fire and Water arms")
    for key in (config["files"].keys() | other["files"].keys()) - {"engine"}:
        if config["files"].get(key) != other["files"].get(key):
            raise ValueError(f"Opening reference differs in {key}")
    reference = collect(folder, other)[0][1]
    if [r[:-1] for r in reference] != [r[:-1] for r in cases]:
        raise ValueError("Incompatible opening fixtures")
    return reference


def opening_changes(reference, cases):
    """Paired difference in the Water vs Fire effect after a rule change."""
    before = {(r.seed, r.reverse): r for r in reference}
    for group, rows in subgroups(cases):
        for metric in ("win", "score"):
            def value(r, key):
                score = r.results[key].score
                return float(score == 1) if metric == "win" else score

            def contrast(group):
                return [value(r, "W") - value(r, "F") for r in group]

            old = [before[r.seed, r.reverse] for r in rows]
            previous, current = contrast(old), contrast(rows)
            shifts = [b - a for a, b in zip(previous, current)]
            rates = {label + "_" + key + "_pct": 100 * sum(value(r, key) for r in sample) / len(sample)
                     for sample, label in ((old, "reference"), (rows, "current")) for key in ("F", "W")}
            yield dict(**group, metric=metric, eligible=len(rows), **rates,
                       reference_W_minus_F_pp=100 * sum(previous) / len(rows),
                       current_W_minus_F_pp=100 * sum(current) / len(rows),
                       **estimate(rows, shifts))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trials", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--reference", type=Path, help="Paired Fire/Water opening trials with earlier rules")
    parser.add_argument("--reference-note", help="Description of the rules change to display above the comparison")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    config = json.loads((args.trials / "config.json").read_text())
    usage = Usage()
    cases, keys, castle_levels, simulations = collect(args.trials, config, usage)
    reference = reference_cases(args.reference, config, cases[1]) if args.reference else None
    if reference:
        write_table(args.out / "opening_changes.csv", opening_changes(reference, cases[1]))
    write_table(args.out / "coverage.csv", coverage(cases, castle_levels))
    write_table(args.out / "usage.csv", usage.rows())
    write_table(args.out / "loadouts.csv", (
        row for tier, trials in cases.items() for group, rows in subgroups(trials)
        for row in choices(rows, keys[tier], group)))
    write_table(args.out / "swaps.csv", (
        row for tier, trials in cases.items() for group, rows in subgroups(trials)
        if not set(group) - {"mode", "weapon", "size"}
        for row in swaps(rows, keys[tier], group)))
    write_table(args.out / "swap_details.csv", (
        row for tier, trials in cases.items() for group, rows in subgroups(trials)
        if set(group) == {"mode"}
        for row in swaps(rows, keys[tier], group, by_core=True)))
    write_table(args.out / "interactions.csv", (
        row for tier, trials in cases.items() for group, rows in subgroups(trials)
        if set(group) == {"mode"}
        for row in interactions(rows, keys[tier], group)))
    data = {field: config[field] for field in ("seed", "seconds", "difficulty", "zone", "target_kills")}
    data.update(skills=SKILLS, keys=keys, special_weapons=sorted(SPECIAL),
                simulations=simulations, best_limit=config.get("best_limit", config["seconds"]),
                cases={tier: [c.compact(keys[tier]) for c in trials] for tier, trials in cases.items()})
    if reference:
        data.update(previous=[c.compact("FW")[-1] for c in reference], note=args.reference_note or "")
    payload = json.dumps(data, ensure_ascii=True, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
    page = Path(__file__).with_name("bot_report.html.in").read_text(encoding="utf-8")
    logo = b64encode((ROOT / "assets" / "OGAN-White.png").read_bytes()).decode("ascii")
    (args.out / "index.html").write_text(page.replace("__LOGO__", logo).replace("__TRIAL_DATA__", payload),
                                         encoding="utf-8")
    print(f"{simulations:,} matches, {len(cases[1]):,} natural controls. Open {args.out / 'index.html'}")


if __name__ == "__main__":
    main()
