# Bots, tournaments and tuning

## Playing a match

The host owns the AI. A bot occupies a normal player slot in the match and appears
in the roster with an AI number, personality and team color. A human joining the
lobby can change the auto team assignments. Use **Manage Bots** to fix a slot to
Red or Blue. The level, mana, casting range, cooldowns, movement, collision,
equipment and respawn rules apply to both people and bots.

Hover over a personality in **Manage Bots** to see its starting element and
priorities. Easy, Normal and Hard vary reaction time, aiming error and how frequently a bot
checks for incoming shots. Personalities are separate from difficulty. For
example, pair **guardian** with **duelist** for an objective-focused player and
a more aggressive fighter. Use **tactician** for stronger area control,
**pyromancer** for fire combos, **berserker** for close combat, or **balanced**
as a generalist. **vanguard** is a water-first player tuned for Castle Charge
with a **duelist** teammate. It favors delivering charges over pursuing fights.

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
reachable swords and hammers up to 12 tiles away and yield to closer teammates
already going for the same drop. They still have to walk into pickup range.

## Headless matches

```sh
./build/rune_arena --headless --help
./build/rune_arena --headless --map classic --mode castle --seed 43 --matches 8 \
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
An empty slot is −1, Fire is 0, Water is 1, Catalyst is 2 and Earth is 3.

To replay a surprising outcome, use the same executable, assets, profiles, map,
teams in the same order, match settings and that individual seed. Add
`--trace build/replay.jsonl --trace-hz 10` to inspect path choices, targets, health,
mana, role, task, equipped runes, the planned combo and both castle totals. Reproducibility is scoped to the same
build and platform. Floating point and standard library random distributions can
vary across toolchains.

## Tournaments

```sh
python3 tools/bot_lab.py tournament --mode castle --maps classic,islands,twinlane \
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
  --maps classic,twinlane --validation-maps islands,default --seed 5101 --rounds 2 \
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
  --maps islands,classic,twinlane,default --rounds 5 --seed 7000 --out build/finals
```

### Example of a follow-up tournament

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

## Decision logic

* [BotDirector](../src/ai/bot_director.cpp) runs on the host. It creates inputs
  before the normal player simulation, refreshes shared world data about four
  times per second and reassigns roles about once a second. Bots know the map,
  altars, team state and pickups. They select nearby enemies within 11 to 14
  tiles, remembering a last sighting for up to 2.5 seconds. Perception uses
  distance, so intervening scenery can hide a shot but does not hide a player.
* [Navigation](../src/ai/navigation.cpp) uses a half-tile A* graph with
  hitbox clearance, connected components, ice walls and danger costs.
  [Steering](../src/ai/movement.cpp) smooths routes, separates players, brakes
  at corners, dodges projectiles and Earth slams, and can grapple toward a route.
* [Strategy](../src/ai/strategy.cpp) runs a reactive behavior tree with separate
  movement and action choices. It checks zone safety, carried charges and
  retreats, then scores alternatives with a preference for finishing the
  current task. Runners work the altar and deposit Catalysts. Guards secure
  approaches or raid a competing altar. When there are multiple altars, teammates
  consider opening a second one, the number of slots to fill and which altars
  are already contested. A solo runner favors a short route and can switch
  altars if an enemy controls the approach. Support can escort a human or AI carrier.
  Hunters pressure opponents. Damage, deaths, proximity and resources change
  assignments. At a friendly castle bots equip the runes unlocked at that level.
* [Spell planning](../src/ai/spell_planner.cpp) uses ordered patterns, active
  runes, actual mana and cooldowns, cast range and projectile obstacles. It
  predicts setup time, activation and flight, and reconsiders aim between
  placements. [Area spells](../src/ai/area_planner.cpp) can spend a Catalyst
  on Fire Flower or Fire Storm in kill modes. Healthy fire specialists can
  look for a fight for up to 14 seconds before heading home with a charge.
  Castle Charge reserves it for delivery. The host resolves every spell using the normal game patterns.
* Edit a copy of [the profiles](../assets/bot_profiles.json) to experiment.
  Names have 1–18 letters, digits, underscores or hyphens. Include all ten
  values, each from 0 to 1.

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
and uninterrupted optimization.
