# Bots, tournaments and tuning

See the [balance report](bot_balance.md) for controlled comparisons of opening runes,
second purchases and late loadouts. [Running the experiments](#multi-profile-training)
covers training all seven profiles and reproducing the castle trials.

## Playing a match

The host owns the AI. A bot occupies a normal player slot in the match and appears
in the roster with an AI number, personality and team color. A human joining the
lobby can change the auto team assignments. Use **Manage Bots** to fix a slot to
Red or Blue. The level, mana, casting range, cooldowns, movement, collision,
equipment and respawn rules apply to both people and bots.

Hover over a personality in **Manage Bots** to see its preferred element and
priorities. Solo Castle Charge players open with Water to pay less per altar slot. Easy, Normal and Hard vary reaction time, aiming error and how frequently a bot
checks for incoming shots. Personalities are separate from difficulty. For
example, pair **guardian** with **duelist** for an objective-focused player and
a more aggressive fighter. Use **tactician** for stronger area control,
**pyromancer** for fire combos, **berserker** for close combat, or **balanced**
as a generalist. **vanguard** favors Water and delivering charges over pursuing fights.

Castle Charge uses the existing [level requirements](../assets/castle_level_requirements.json).
The default costs to advance are 100, 300, 600 and 1,000, so reaching level 5 takes
2,000 total energy. Casting a Catalyst starts a gradual deposit. At timeout only
the energy already added counts. Teams are compared to a hundredth of an energy
unit. The HUD shows both the progress within the current level and the total.
The end screen shows each player's energy contribution to their own castle and
graphs the energy each side accumulated over time. Ties at timeout
and teams reaching level 5 in the same simulation tick are draws. Castle Charge
keeps the zone open so both castles remain accessible.

In every mode, when several players touch a Catalyst on the same tick, the
closest eligible player takes it. Distance is measured between hitbox centers.
A seeded draw resolves exact ties. A player already carrying the maximum cannot
block someone else from collecting a charge. These rules also apply to humans.

In Castle Charge, fighters break off pursuits of empty-handed enemies near the
enemy castle. They can still attack while leaving, contest a nearby altar or
intercept a visible carrier. Hunters can take an unguarded altar themselves.
In kill modes the bots still pursue opponents at spawn. Unarmed bots consider
reachable weapons, including Tide Hooks and staves, and yield to closer teammates
already going for the same drop. They still have to walk into pickup range.

## Headless matches

```sh
./build/rune_arena --headless --help
./build/rune_arena --headless --map islands --mode castle --seed 43 --matches 8 \
  --red tactician,duelist --blue balanced,guardian --results build/series.json
./build/rune_arena --headless --map islands --mode best --target-kills 5 --seconds 240 \
  --difficulty hard --bot-a pyromancer --bot-b berserker --team-size 2 --no-zone
```

The same executable runs the authoritative host simulation at 60 fixed ticks per
simulated second, as fast as the machine allows. It loads gameplay data, map
images and sprite timing metadata. It skips window creation, audio, user
settings, input polling, LAN discovery, connections, rendering and frame pacing.
The game still needs its normal linked runtime libraries and the `assets`
directory. The build copies assets next to the executable. Assets in the current
working directory take precedence.

| Option | Default | Meaning |
| --- | --- | --- |
| `--map` | `twinlane` | Map name, PNG file or layered map directory. `default_old` has no altar and only works in kill modes. |
| `--mode` | `castle` | `castle`, `kills` for Most Kills, or `best` for Best Of. |
| `--red`, `--blue` | `balanced`, `guardian` | Profile name or comma-separated roster. `--bot-a` and `--bot-b` are aliases. |
| `--team-size` | 1 | Repeat each single-name side 1 to 4 times. An explicit roster gives the exact members. At most eight bots in total. |
| `--difficulty` | `normal` | `easy`, `normal`, or `hard` for both sides. |
| `--red-loadout`, `--blue-loadout` | Automatic | Lock the first player on the given side to a [test purchase](#castle-trials) only while its cost equals the available points. |
| `--seconds` | 300 | Round length. In Best Of this caps the simulation and produces a draw if neither side reaches the target. |
| `--target-kills` | 5 | Best Of victory threshold. |
| `--no-zone` | Off | Disable shrinking in kill modes. Castle Charge always disables it. |
| `--seed`, `--matches` | 1, 1 | Start at an unsigned 32-bit seed and increment it per match, wrapping at 2³². |
| `--profiles` | `assets/bot_profiles.json` | Use a complete alternative catalog. Also works in the graphical game. |
| `--results` | Standard output | One JSON document containing settings, a `matches` array and win/draw counts. |
| `--trace`, `--trace-hz` | Off, 1 | Optional JSON Lines file with 1 to 60 samples per simulated second and the last tick. |

Each match records the seed, ticks, winner, ending reason (`level_5`, `timeout`,
`kills` or `limit`), team energy, level and kills. Player statistics include
damage by source, completed spells, accepted rune placements, altar work, control
runes, Catalyst pickups and deposits, castle energy contributed, equipment,
potions, hook use, dodges, movement, role changes and ticks per role and task. A deposit counts when
charging starts. `stuck_seconds` estimates time spent trying to move without
making progress. `immobilized_seconds` tracks stuns, grappling pulls and severe
slows separately. Trace positions, goals and waypoints are in tiles. Velocities are in world
pixels per second. The four entries in `loadout` use the game's rune IDs.
An empty slot is −1, Fire is 0, Water is 1, Catalyst is 2, Earth is 3 and Arcane is 5.
ID 4 is reserved for Fire Storm. The final `skills` field includes every upgrade.
`purchases` gives the tick, weapon, resource totals, lead and cumulative combat
statistics at each actual change. `mastery` counts special releases and hits,
`staff` separates the four orb elements and effects, and `tactics` records
searches, ambushes, route choices and dodges. `mana_spent` includes orb activation.
Trace samples also show the equipped weapon, offhand, mastery charge, cooldown
and whether the player is concealed.

To replay a surprising outcome, use the same executable, assets, profiles, map,
teams in the same order, match settings and that individual seed. Add
`--trace build/replay.jsonl --trace-hz 10` to inspect path choices, targets, health,
mana, role, task, equipped runes, the planned combo and both castle totals. Reproducibility is scoped to the same
build and platform. Floating point and standard library random distributions can
vary across toolchains.

## Tournaments

```sh
python3 tools/bot_lab.py tournament --mode castle --maps default,islands,twinlane \
  --players balanced+duelist,guardian+berserker,tactician+pyromancer \
  --team-size 2 --rounds 3 --seed 100 --jobs 2 --out build/team-league
```

The command plays every unordered pairing on every selected map, swapping colors
on the same seed. This example plays 3 pairs × 3 maps × 3 seeds × 2 colors = 54
games. The winner gets one point and each side gets half a point for a draw.
The signed energy margin breaks standings ties in Castle Charge. Kill modes use
kill margin. The output folder contains the exact catalog in `profiles.json`
and all fixtures, statistics and standings in `tournament.json`. Inspect
`side_results` for red wins, blue wins and draws per map. A consistent color
advantage across mirrored matches can point to unequal routes or game rules.
The driver writes matches as they finish in fixture order, keeping only a
limited number of batches in memory.

Open `report.html` in the output directory to filter by map and select a team.
The opponent table lists the closest loss to each rival. Click its side and seed
to get a command to rerun that match with a trace, using the catalog next to
the report. The HTML works offline. If you use a custom executable, substitute
its path at the start of the command.

Omit `--players` to enter every personality. A single profile name fills the
entire team. Use `+` between team members and commas between entrants. Set
`--jobs` to control concurrent simulation processes (default 2). The driver
accepts the same `--mode`, `--seconds`, `--target-kills`, `--no-zone`,
`--difficulty` and `--profiles` options as the runner. Use `--binary PATH` for
a different executable. Run either subcommand with `--help` for options.

## Evolutionary tuning

```sh
python3 tools/bot_lab.py evolve --name prospect --base balanced --team-size 2 \
  --partners duelist --opponents balanced+duelist,guardian+berserker,tactician+pyromancer \
  --maps islands,twinlane --validation-maps default --seed 5101 --rounds 2 \
  --population 8 --generations 5 --validation-rounds 12 --jobs 3 --out build/experiment
```

This evolves one personality with a fixed teammate. With no partners the whole
team uses the candidate. Each candidate plays the same map, opponent and seed
pairs, including both sides. The initial population includes the baseline.
Selection ranks by match points and then by objective margin. The best
candidate survives unchanged. The top third (at least two parents) provide
traits by uniform crossover. Gaussian mutations decrease in scale over
generations, with values clamped to the supported interval. `--mutation`
sets the initial standard deviation, default 0.16. Learning happens offline.
Only the numeric traits change. The behavior tree and rules stay fixed.

* `checkpoint.json` contains run settings, original profiles and every ranked
  generation. Repeat the command with `--resume` and the same output directory
  to continue from its last complete generation. You may increase
  `--generations`, change `--jobs` or adjust `--validation-rounds`. Keep the same
  build and game assets. A resumed run loads the original catalog from its
  checkpoint. An explicit `--profiles` file must match that catalog.
* `validation.json` compares the original and the selected traits on fresh
  seeds. These games never influence breeding. Use `--validation-maps` to
  reserve entire maps as well. Use `--validation-rounds 12` to play twelve fresh
  seeds per map instead of the default `--rounds`. This also works with
  `--resume` after training to recheck the same candidate on more fixtures.
  A higher training score can fail to generalize.
* `profiles.json` includes the candidate under `--name` (default `evolved`)
  and the source profiles. It is exported even when validation is worse.
  The built-in catalog stays unchanged. Test the candidate against other
  opponents or human players before adopting it.

```sh
./build/rune_arena --windowed --profiles build/experiment/profiles.json
python3 tools/bot_lab.py tournament --profiles build/experiment/profiles.json \
  --players prospect+duelist,balanced+duelist,guardian+tactician --team-size 2 \
  --maps islands,twinlane,default --rounds 5 --seed 7000 --out build/finals
```

### Historical example of a follow-up tournament

**vanguard** came from an earlier five-generation run with the same partner and
opponents, before the bots learned to detour for Water on the return trip. A new
training run with the command above produced **prospect**. To compare both
against the original **balanced** and the other reference teams on new seeds,
run this after the training example.

```sh
python3 tools/bot_lab.py tournament --profiles build/experiment/profiles.json \
  --players vanguard+duelist,balanced+duelist,guardian+berserker,tactician+pyromancer,guardian+duelist,prospect+duelist \
  --maps islands,default,classic,twinlane --rounds 12 --team-size 2 --seed 24960 \
  --seconds 300 --jobs 3 --out build/comparison
```

These were the standings in a 1,440-match Castle Charge run on Linux. Each
team played 480 games. The maps and partners matter. For example, **prospect**
and **duelist** took 93 points on Classic and 30 on Islands in 120 games each.

| Team | Wins | Draws | Losses | Points |
| --- | ---: | ---: | ---: | ---: |
| tactician + pyromancer | 293 | 0 | 187 | 293 |
| vanguard + duelist | 263 | 2 | 215 | 264 |
| guardian + duelist | 259 | 1 | 220 | 259.5 |
| prospect + duelist | 232 | 0 | 248 | 232 |
| guardian + berserker | 230 | 1 | 249 | 230.5 |
| balanced + duelist | 161 | 0 | 319 | 161 |

The run included 297 level 5 finishes and 1,143 timeouts, including two draws.
Other seeds, human opponents, different maps or changes to the game rules can
produce different rankings.

## Multi-profile training

The league keeps a separate population for each name. Its [trait bounds](../tools/bot_league.py)
preserve the identifying play styles. Each generation plays the same paired
fixtures on both colors against starting, current, previous and Fire- or
Water-biased opponents. Team size, partners, seat, difficulty, circles and
map vary. `islands_2` stays out of the league. Selection takes finalists from
the whole archive and includes the initial profiles as candidates.

```sh
python3 tools/bot_league.py --profiles assets/bot_profiles.json --out build/league \
  --seed 5000000 --population 32 --generations 32 --pairs 56 --jobs 12
python3 tools/bot_league.py --profiles assets/bot_profiles.json --select build/league \
  --out build/selection --seed 6000000 --population 16 --pairs 720 --jobs 12
```

These are large runs. For a smoke test, use `--population 4 --generations 1 --pairs 2`.
Use the same starting catalog in both commands. The first command trains
from whatever is installed at launch. Training again from the shipped winners
starts a new experiment. Give the second command a fresh seed range. To resume,
use the same arguments with `--resume`. The scripts check the input catalog,
engine, data files, maps and training scripts. You can change `--jobs`.
The league trains on five-minute timed rounds and gives a race to five kills
a separate 1,200-second simulation limit. Pass `--best-limit 300` to reproduce
the shorter limit used for the first 32 generations of the original study.
The league rewards wins (74%), objective margin (22%) and the candidate's
kills minus deaths (4%), with a penalty of up to four points in a hundred
for stalled movement. Margin and combat terms use a bounded curve. A draw
earns half the win credit. A leader's training score depends on the opponents
and fixtures for that generation.

Use `--profiles build/selection/selected.json` in a fresh headless tournament to
check the finalists. To ship them, put the chosen catalog in
`assets/bot_profiles.json`, update the build's asset copy and restart the game.
The host loads the traits at startup. Changes to the C++ behavior tree require
a rebuild.

### Training a whole team

Individual rankings can miss how one bot changes the value of its partners.
[The team optimizer](../tools/bot_rosters.py) starts from two complete
catalogs with matching names and order. To try it after an individual league,
use the original profiles and the first selection as the two parents.

```sh
python3 tools/bot_rosters.py --profiles assets/bot_profiles.json \
  --alternate build/selection/selected.json --out build/rosters \
  --generations 24 --population 28 --blocks 6 --seed 15600000 --jobs 12
python3 tools/bot_rosters.py --profiles assets/bot_profiles.json \
  --alternate build/selection/selected.json --select build/rosters --out build/team-vote \
  --population 14 --blocks 84 --seed 15700000 --jobs 12
```

A block plays all three modes and all four team sizes, with every personality
in every seat, on both colors. Seven personalities give 168 games per
candidate per block. Most opponents use the same lineup. The rest draw a
different lineup or combine personalities from multiple generations.
A whole team earns one reward based on the match result (84%) and a bounded
margin in the mode's scoring units (16%). The next generation inherits
pieces of strong catalogs, including personality variants that helped
in the games they actually played. The original catalogs and top teams
also compete unchanged. For a quick run use one block, four candidates
and two generations. Both steps support `--resume`.

Compare the resulting `selected.json` against the originals in fresh matches
before installing it. A high score in the training league can conceal a
weakness when several of the new personalities are teammates.

## Castle trials

A purchase costs one point per letter. Fire (`F`), Water (`W`) and Weapon
Mastery (`K`) are legal at level 1. Level 2 adds Earth (`E`), Arcane (`A`),
Health (`H`) and Mana (`M`). There are two points at level 2 and three at
level 3 or higher. Catalyst is automatic. Use unique letters in `FWEAHMK`
order in the experiment scripts.

```sh
./build/rune_arena --headless --mode castle --map twinlane_grass \
  --red duelist,guardian --blue tactician,balanced --red-loadout FAH --seed 314
./build/rune_arena --headless --mode kills --map twinlane \
  --red duelist,guardian,tactician --blue balanced,berserker,vanguard \
  --red-loadout F,-,W --blue-loadout W,W,W --seed 315
python3 tools/bot_balance.py --out build/opening --seed 7000000 --pairs 7 \
  --arms F,W,K --jobs 6 --no-zone
python3 tools/bot_report.py build/opening --out build/opening-report
```

In a direct headless match, list purchases in seat order. The second example
fixes the first and third red openings, leaves the middle seat adaptive, and
has all three blue players start with Water. A single entry affects only
the first player, including with `--team-size`. Missing entries stay adaptive.

To reproduce the zone-off [balance report](bot_balance.md), run the full
purchase study on the released profiles. The first command resimulates
each alternative from the start of the match. The report's Ice Wave
comparison also requires a reference build with the previous shard damage.

```sh
python3 tools/bot_balance.py --binary build/rune_arena --profiles assets/bot_profiles.json \
  --out build/balance-replay --seed 17000000 --pairs 7 --no-zone --jobs 8
python3 tools/bot_report.py build/balance-replay --out build/balance-replay-report
```

Omit `--arms` to test all 59 full purchases. Each pair adds one seed per
map, mode and team size, played in both colors. Use multiples of seven to
balance the test seat across the seven profiles. `--resume` reuses complete blocks.
Castle Charge and Most Kills use `--seconds` (default 300). The race to a
kill target has no game clock, so `bot_balance.py` gives it a separate
`--best-limit` safety cap (default 1,200 seconds). The report marks any
unfinished races and includes them in the draw total. Check the
`unfinished` column before drawing conclusions about high kill targets.
The trial runs the ordinary controller until the first player on the chosen
team actually shops with the requested point count. It then applies those
skills via the castle and keeps that loadout for that tier. When capacity
increases, normal buying resumes at the next shop. If a team skips a shop,
its matches do not contribute to estimates for that tier.

The report contains a self-contained `index.html`, `coverage.csv` (how often
each shop occurs), `loadouts.csv` (outcomes and paired changes) and `swaps.csv`
(average changes for a single skill). `swap_details.csv` lists the exact
before and after loadouts for every one-point swap. Open the HTML directly
in a browser. Choose **Mastery weapon** under **Weapon at purchase** to
compare purchases made while holding a sword, hammer or Tide Hook. A later
weapon drop can change the value of Mastery in either direction.
Choose **Hold fixed** to see every loadout with Arcane or to compare
Fire and Water alongside Earth and Health. At level 3 the **Previous loadout** filter
(`prior` in the CSV) identifies the skills the wizard brought to the shop.
Select the same pair in both filters to compare where to spend the last point
without swapping out earlier purchases. Filter by purchase time to distinguish
a fast level 3 from an upgrade in the final minute of a 300-second match.
Use separate output folders for different rules, such as a higher Best Of target.

Use `interactions.csv` to check whether the same change works better with
one rune than another. For example, take rows with Fire removed and Water
added, with Earth first and Arcane second. The first column of effects
compares Water + Earth with Fire + Earth. The second compares Water + Arcane
with Fire + Arcane. `win_delta_pp` gives the first change minus the second.
At tier three each comparison keeps a third skill constant across all four
builds, averaging over available choices of that skill within each match.
The family intervals adjust for 60 comparisons per mode and tier. A large
difference can reflect how well bots exploit a pairing or how poorly they
use its alternative.

In `coverage.csv`, `unlocked` counts controls where the team earned that
point. Of these, `eligible` counts actual purchases, `skipped` counts
wizards who went straight to a higher tier, and `unspent` counts those
who never spent that point before the match ended. `reached_pct` uses all
controls as the denominator, `purchased_if_unlocked_pct` only those
who earned the point.

The `mean_tier_*` statistics and the spell, mastery and staff counts in
`usage.csv` stop at the next tier's
actual purchase or at match end. Other per-player averages cover the remainder
of the match after the purchase. The time a skill stays equipped can affect
the number of casts. The usage table also shows events per minute and the
share of eligible matches with at least one such event. Hits can include
several targets and delayed effects of a cast made before shopping.
For close games, `situation=close` filters to a gap of at most one deposit
(100 energy) or one kill at the time of shopping. A forced `win_pct` uses all
eligible games. The descriptive `observed_win_pct` covers only natural picks,
which can be skewed by the score, profile or equipment before shopping.

To check how a rule change affects Water relative to Fire, run the earlier
executable with the same profiles, fixtures and `--arms F,W`. Pass that trial
directory to `bot_report.py` via `--reference`. Use `--reference-note` to
identify what changed. The opening panel in the HTML and `opening_changes.csv`
show the paired change in the Water minus Fire gap for both outright wins
and draw-adjusted score. Both runs need identical seeds, seat order, settings,
map and gameplay data files, and profiles.

## Decision logic

* [BotDirector](../src/ai/bot_director.cpp) runs on the host. It creates inputs
  before the normal player simulation, refreshes shared world data about four
  times per second and reassigns roles about once a second. Bots know the map,
  altars, team state and pickups. They select nearby enemies within 11 to 14
  tiles, remembering a last sighting for up to 2.5 seconds. Tall grass blocks
  their view under the same rules as human players. Bots can investigate a
  last sighting and regain sight through nearby teammates. [Grass searches](../src/ai/grass.cpp)
  use the last visible heading, check nearby cover and expire. Concealed
  opponents supply no new positions. When all contacts disappear in a kill
  match, Normal and Hard bots without a better task can patrol unchecked
  patches outside the team's reveal range. These sweeps replace an empty
  spawn patrol only after comparing pickups and castle trips. A wounded bot still searches when
  behind. With a timed lead or a tie in the last 20 seconds it can instead
  protect the score from cover. Bots can withhold actions that would reveal
  them. Other scenery can block a shot without blocking sight.
* [Navigation](../src/ai/navigation.cpp) uses a half-tile A* graph with
  hitbox clearance, connected components, ice walls and danger costs.
  [Steering](../src/ai/movement.cpp) smooths routes, separates players, brakes
  at corners, dodges projectiles and Earth slams, and can grapple toward a route.
  Bots resume steering before a Rolling Band ends. A Fire-equipped carrier
  cut off by a wall probes a second path through ice, stops at the last
  walkable point and targets the obstructing segment. The movement path
  always respects solid walls, water and scenery. In Best Of or when
  trailing in Most Kills, the final circle can leave opponents on
  disconnected shores. When chasing an enemy or a weapon, a bot with a full
  mana bar or a long spell of missed attacks can try a short flanking
  route through the storm. It estimates exposure from its walking speed
  and health, commits to a safe landing, and checks for new obstacles.
* [Strategy](../src/ai/strategy.cpp) runs a reactive behavior tree with separate
  movement and action choices. It checks zone safety, carried charges and
  retreats, then scores alternatives with a preference for finishing the
  current task. Runners work the altar and deposit Catalysts. Guards secure
  approaches or raid a competing altar. When there are multiple altars, teammates
  consider opening a second one, the number of slots to fill and which altars
  are already contested. A solo runner favors a short route and can switch
  altars if an enemy controls the approach. Support can escort a human or AI carrier.
  Hunters pressure opponents. Damage, deaths, proximity and resources change
  assignments. Bots count empty slots and their actual mana cost, including
  enemy influence, and consider who can reach the pickup and how much time
  remains to bank it. They may attack or wait instead of spending their last
  mana to complete an altar for a rival. In a timed duel they give altar
  runs less weight after reaching castle level two. A team can send one
  wizard for a Catalyst while a second keeps pressure on the opponent.
  A visible minimap contact can replace a spawn patrol even when a
  low-value pickup competes for the same trip.
* [Castle purchases](../src/ai/loadout.cpp) compare combinations of elemental
  runes, health, mana and mastery. Bots value weapon compatibility and pair
  synergies. [Weapons](../src/ai/weapons.cpp) covers charge timing, safe dash
  paths, the chained and unchained Tide Hook, Heavy Strike and using nearby
  runes or placing new anchors to fire the staff. A Water orb can keep
  a slowed opponent below the mana cost of every rune. Both the staff
  wielder and the opponent can close for a melee hit to break the cycle.
  Without a ranged spell,
  a solo wizard can detour to open a vase with Magic Wave. A distant
  enemy coming into view will no longer interrupt this attack.
* [Arcane spells](../src/ai/arcane.cpp) include predicting where a displaced Fire
  rune will explode, and placing a Rolling Band along an open route.
* [Spell planning](../src/ai/spell_planner.cpp) uses ordered patterns, active
  runes, actual mana and cooldowns, cast range and projectile obstacles. It
  predicts setup time, activation and flight, and reconsiders aim between
  placements. In kill modes a wizard waiting for an affordable shot can try
  another visible enemy. A bot checks whether its intended shot at a wizard
  would instead hit cover, including an Ice Wave that would keep healing
  the wall pinning a target. A wizard with spare mana can use Fire to free a
  stationary teammate caught inside a wall. It budgets for two Fire Bolts
  or Ice Waves before laying an isolated Earth trap up to two tiles ahead
  of a moving enemy. Earth without either ranged option stays available
  for immediate defense.
* [Area spells](../src/ai/area_planner.cpp) can spend a Catalyst
  on Fire Flower, Fire Storm or Mana Crystal in kill modes. Bots consider
  a crystal near a teammate who can use the extra mana. They check coverage
  again before spending the Catalyst. Healthy fire specialists can
  look for a fight for up to 14 seconds before heading home with a charge.
  Castle Charge reserves it for delivery. The host resolves every spell using the normal game patterns.
* Edit a copy of [the profiles](../assets/bot_profiles.json) to experiment.
  Names have 1–18 letters, digits, underscores or hyphens. Values range from
  0 to 1. The first ten traits are required. The last seven have defaults for
  older catalogs.

| Trait | Higher values favor |
| --- | --- |
| `aggression` | Chasing, raiding and closing the distance |
| `objective` | Runner assignments and altar work |
| `control` | Holding lanes, influence and cover for carriers |
| `retreat` | Breaking contact earlier at low health |
| `prediction` | Leading a moving target further |
| `reserve` | Keeping mana in reserve for later |
| `loot` | Seeking weapons, mobility items and supplies |
| `dodge` | Greater avoidance of map threats and earlier dodges |
| `water` | Water over fire for the opening loadout at 0.5 or higher, and more Ice Waves |
| `combo` | Setting up new patterns and investing in longer combinations |
| `arcane` | Arcane pairings, Fire Explosion and Rolling Band |
| `mastery` | Equipping Weapon Mastery and charging specials |
| `health` | Buying the Health upgrade |
| `mana` | Buying the Mana upgrade |
| `search` | Searching longer around a target's last sighting |
| `contest` | Contesting pickups and intercepting opponents |
| `channel` | Engaging at range with staff orbs |

## Tests

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build -j4
ctest --test-dir build --output-on-failure
```

Use `-C Release` with CTest for a multi-configuration build. The C++ tests cover
decision priorities, scoring, contested pickups, blocked paths, hazards, team assignment and network
ownership. When Python 3 is available, CTest also launches display-free matches,
checks batch reproducibility, runs mirrored tournaments and compares resumed
and uninterrupted optimization. They also check hidden targets, masteries, staff
casts, altar decisions, trial eligibility, mirrored fixtures and report output.
