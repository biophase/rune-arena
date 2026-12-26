# OGAN bot balance with the zone off

The new AI won **1,583 of 1,680 games (94.2%)** against the previous game bots under the same rules. The strongest opening depended on the objective. **Fire led by 13.9 percentage points in first-to-five. Water led by 27.1 points in solo Castle Charge.** Health was the most consistent upgrade to investigate. Receiving a weapon raised the chance of a kill within ten seconds by 6.5 points and a team win by 4.5 points.

The main tests cover five maps, three modes, 1v1 through 4v4 and seven bot personalities, all **without a closing zone**. The report separates these results from earlier training with a mixture of rules. The numbers describe bots playing other bots. Human balance remains an open question.

## Balancing priorities

1. **Keep the current Ice Wave change for a human playtest.** Compare a solo Castle Charge game with a race to five. Water buys cheap altar access and Fire can finish a short race before altar efficiency pays off. A global win rate hides that choice.
2. **Check Health before buffing an entire element.** Test the same third point with Fire or Water already equipped. The difference between having and losing a basic ranged spell is larger than many differences between its partners. Earth and Arcane depend on setup, and the bots use their more complicated combinations unevenly.
3. **Separate weapon strength from access to Mastery.** The short-term reward for a pickup is measurable. Most shop visits happen unarmed. Observe how often players want to buy Mastery when they already hold a compatible weapon, and how much time they would lose by returning to the castle.
4. **Try the Hammer in a matched item test before reducing its damage.** It has the largest measured short-term kill increase. The wizards receiving it already faced more immediate kill opportunities than those receiving a Sword.
5. **Leave space for specialists.** A tactic that is rare in the winning profiles deserves a scenario where using it makes sense. A bot that seldom casts a spell supplies little evidence of the spell’s strength in experienced hands.

The only combat balance change applied here is the requested Ice Wave reduction. The game uses the selected AI settings and situational choices. The fixed shop choices and empty weapon pickups exist only in the experiments.

## First rune

The 840 opening decisions cover all five maps, all three modes and equal numbers of 1v1 through 4v4 games. We replayed each decision with Fire, Water and Mastery. The other wizards remained free to choose. The percentages are **team wins**, including draws in the denominator. The difference is Water minus Fire in percentage points (pp). Positive values favor Water. Intervals in this section are for one paired comparison at a time.

| Mode | Decisions | Adaptive | Fire | Water | Mastery | Gap | 95% interval |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Pooled | 840 | 45.1% | 45.2% | 40.1% | 17.7% | −5.1 | −9.7 to −0.5 |
| Castle Charge | 280 | 46.8% | 41.8% | 47.5% | 18.9% | +5.7 | −2.0 to +13.4 |
| Most Kills | 280 | 37.5% | 38.2% | 31.1% | 17.9% | −7.1 | −15.0 to +0.7 |
| First to five | 280 | 51.1% | 55.7% | 41.8% | 16.4% | −13.9 | −22.1 to −5.8 |

**Fire has the stronger overall opening at 45.2% versus 40.1%.** The current adaptive mix scored 45.1% outright wins. The modest pooled difference between Fire and Water hides two opposing results. In first-to-five the Fire advantage is clear in this sample. In Castle Charge the evidence for Water is concentrated in duels. Most Kills leans Fire, with an interval that still permits a small Water advantage.

**The solo Castle Charge rule earned its place.** Water costs two fewer mana per ordinary altar slot. With Water, solo bots made 12.71 deposits per match against 10.79 with Fire, despite fewer kills (0.61 versus 1.01). Teammates can share the altar cost in larger games. With four players per team we saw no clear advantage to forcing Water on the test wizard.

**Opening with Mastery is a costly gamble.** The player begins without a main weapon. Buying Mastery first gives up the reliable basic two-rune attack and depends on finding equipment. This is a reason to explain the requirement in the castle menu. It says little about a charged attack once the player actually holds a weapon.

### Team size and opening rune

Each row compares the same wizards on both sides. A team size splits each mode into four small samples. Treat the size breakdown as a guide to playtesting.

| Mode | Teams | Decisions | Fire | Water | Gap | 95% interval |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Castle Charge | 1v1 | 70 | 22.9% | 50.0% | +27.1 | +13.6 to +40.7 |
| Castle Charge | 2v2 | 70 | 44.3% | 50.0% | +5.7 | −7.5 to +18.9 |
| Castle Charge | 3v3 | 70 | 45.7% | 45.7% | 0.0 | −15.6 to +15.6 |
| Castle Charge | 4v4 | 70 | 54.3% | 44.3% | −10.0 | −26.9 to +7.0 |
| Most Kills | 1v1 | 70 | 28.6% | 30.0% | +1.4 | −12.8 to +15.6 |
| Most Kills | 2v2 | 70 | 41.4% | 28.6% | −12.9 | −31.4 to +5.7 |
| Most Kills | 3v3 | 70 | 42.9% | 34.3% | −8.6 | −24.9 to +7.7 |
| Most Kills | 4v4 | 70 | 40.0% | 31.4% | −8.6 | −22.2 to +5.0 |
| First to five | 1v1 | 70 | 67.1% | 44.3% | −22.9 | −40.1 to −5.7 |
| First to five | 2v2 | 70 | 51.4% | 45.7% | −5.7 | −22.7 to +11.2 |
| First to five | 3v3 | 70 | 47.1% | 28.6% | −18.6 | −35.2 to −2.0 |
| First to five | 4v4 | 70 | 57.1% | 48.6% | −8.6 | −22.8 to +5.6 |

### What changed with Ice Wave?

We repeated the Fire and Water openings on the same fixtures with old and current shard damage. Both teams play under the same damage rule. The last column estimates the change in Water’s win advantage over Fire. It includes the effect of opponents also having access to the spell.

| Mode | Old Fire | Old Water | Old gap | New gap | Shift in pp [95%] |
| --- | ---: | ---: | ---: | ---: | ---: |
| Pooled | 41.2% | 50.8% | +9.6 | −5.1 | −14.8 [−20.8 to −8.7] |
| Castle Charge | 38.2% | 51.1% | +12.9 | +5.7 | −7.1 [−17.4 to +3.1] |
| Most Kills | 39.6% | 42.1% | +2.5 | −7.1 | −9.6 [−20.4 to +1.1] |
| First to five | 45.7% | 59.3% | +13.6 | −13.9 | −27.5 [−37.6 to −17.4] |

The old damage gave Water a **9.6-point** pooled advantage. After the reduction, Water trailed by **5.1 points**. The paired change was **−14.8 points**, with the clearest swing in first-to-five. This is a meaningful balance shift. Before taking more damage away, I would check whether a Water start can still contest the first engagement on a kill map. A future test at 5 HP per shard could separate the benefit of the first point of reduction from the second. The installed value remains 4.

The reference uses another 2,520 simulations, with the old shard value in both the combat code and the bot's damage estimate. The same trained personalities play both variants. A roster optimized specifically for 6 HP could respond differently.

## Reaching the shop

We ran **39,193 simulations** in the main study, including 840 normal games. Each alternative branches from an actual purchase by one wizard. At two points they can choose any pair. At three they can rebuild into any triple. A wizard who skips a two-point shop may still reach three. Decisions at different tiers have separate starting positions and cannot be added together.

| Mode | Points | Unlocked | Bought | Median time | Already ahead | Mean time in tier | Adaptive wins |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Castle Charge | 2 | 280 | 203 | 61 s | 48.3% | 81.2 s | 45.8% |
| Castle Charge | 3 | 280 | 278 | 140 s | 51.1% | 136.7 s | 46.8% |
| Most Kills | 2 | 280 | 278 | 52 s | 29.9% | 114.3 s | 37.1% |
| Most Kills | 3 | 254 | 245 | 145 s | 38.4% | 145.6 s | 39.2% |
| First to five | 2 | 276 | 247 | 52 s | 30.4% | 80.6 s | 54.3% |
| First to five | 3 | 84 | 64 | 194 s | 21.9% | 135.7 s | 64.1% |

“Already ahead” uses castle energy or kills just before buying. The final column measures how often the team won if the wizard continued shopping normally. Even in short races, a three-point purchase may be possible but leave little time to change the result.

**Read the last column before comparing late builds.** A win rate among players who reached a third shop only describes the games where they got there. In a race to five, the quickest victories and defeats often finish before that shopping trip. A strong late build in those slower matches can have very little effect on the average race.

### Leading combinations by mode

These are the highest observed win rates at each tier, with all ties shown. Selecting the largest value from a long list favors lucky results. Each interval adjusts for testing the 21 pairs or 35 triples in that mode against adaptive shopping. The full tables at the end include all alternatives.

| Mode | Points | Skills | Wins | Δ pp | Adjusted 95% interval |
| --- | ---: | ---: | ---: | ---: | ---: |
| Castle Charge | 2 | Fire + Health | 50.7% | +4.9 | −5.6 to +15.4 |
| Most Kills | 2 | Fire + Health | 36.7% | −0.4 | −7.4 to +6.7 |
| First to five | 2 | Water + Health | 55.9% | +1.6 | −6.4 to +9.6 |
| Castle Charge | 3 | Water + Arcane + Health | 51.1% | +4.3 | −5.0 to +13.6 |
| Castle Charge | 3 | Water + Health + Mastery | 51.1% | +4.3 | −5.1 to +13.7 |
| Most Kills | 3 | Fire + Earth + Health | 44.5% | +5.3 | −6.3 to +17.0 |
| First to five | 3 | Fire + Water + Health | 71.9% | +7.8 | −6.9 to +22.6 |

**Health appears in every leading build above.** No fixed loadout had a clear advantage over adaptive shopping after adjusting for the number of choices. The strongest recurring pattern is visible when holding the other skills fixed. Replacing Health with Mana cost **4.1 pp** at both two and three points, averaged over builds that retained a rune. Replacing Health with Mastery cost **5.3 pp** at three points. Most of these wizards reached the castle unarmed.

* **Castle Charge** had 278 three-point visits in 280 controls. Water + Arcane + Health and Water + Health + Mastery tied at 51.1%. Water + Earth + Health followed closely at 50.4%. This is weak evidence for choosing one of these over the others.
* **Most Kills** favored Fire + Earth + Health in the raw results at 44.5%, compared with 39.2% for adaptive shopping at the same visits. The adjusted interval permits both a modest loss and a substantial gain. This is the combination I would test first against Fire + Arcane + Health.
* **First to five** reached the third shop in only 64 of 280 controls. Of those visits, 48 came from duels, 15 from 2v2, one from 3v3 and none from 4v4. The 71.9% observed for Fire + Water + Health mostly describes slow duels. The map and opening choice matter more for testing a 4v4 race.

## Which skill is worth the point?

For each row, keep all other skills and change one point. Both builds must retain a rune. A positive value favors the skill on the right. Each legal shared set receives equal weight within a decision. This avoids giving extra credit to frequently bought skills. The pooled column weights eligible purchases equally across modes. Its intervals cover the 21 possible skill swaps at each tier. Mode columns are descriptive.

| Points | Exchange | Castle | Kills | Race 5 | Pooled | Adjusted 95% interval |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | Fire → Water | +2.9 | −3.4 | −2.3 | −1.3 | −4.6 to +2.0 |
| 2 | Fire → Earth | −2.4 | −7.8 | −17.7 | −9.7 | −13.1 to −6.2 |
| 2 | Fire → Arcane | −2.7 | −8.0 | −13.7 | −8.4 | −12.0 to −4.9 |
| 2 | Water → Earth | −5.2 | −4.5 | −15.4 | −8.4 | −11.9 to −4.9 |
| 2 | Water → Arcane | −5.5 | −4.6 | −11.3 | −7.1 | −10.7 to −3.6 |
| 2 | Earth → Arcane | −0.3 | −0.1 | +4.0 | +1.2 | −1.6 to +4.0 |
| 2 | Fire → Health | +1.8 | −4.7 | −5.7 | −3.2 | −7.0 to +0.6 |
| 2 | Water → Health | −1.3 | −0.5 | −4.5 | −2.1 | −5.7 to +1.6 |
| 2 | Earth → Health | +2.6 | +1.1 | +10.3 | +4.6 | +1.0 to +8.3 |
| 2 | Arcane → Health | +3.6 | +3.8 | +7.2 | +4.9 | +1.1 to +8.7 |
| 2 | Health → Mana | −2.6 | −2.3 | −7.4 | −4.1 | −7.2 to −1.1 |
| 2 | Health → Mastery | −1.2 | −3.5 | −7.5 | −4.2 | −6.9 to −1.5 |
| 2 | Mana → Mastery | +1.4 | −1.2 | −0.1 | −0.1 | −2.9 to +2.7 |
| 3 | Fire → Water | +2.9 | −6.4 | +0.2 | −1.3 | −4.0 to +1.4 |
| 3 | Fire → Earth | −5.7 | −10.2 | −18.0 | −8.9 | −11.4 to −6.4 |
| 3 | Fire → Arcane | −5.8 | −10.4 | −19.4 | −9.2 | −11.7 to −6.7 |
| 3 | Water → Earth | −8.6 | −3.8 | −18.1 | −7.6 | −10.4 to −4.9 |
| 3 | Water → Arcane | −8.6 | −4.0 | −19.5 | −7.9 | −10.6 to −5.1 |
| 3 | Earth → Arcane | −0.1 | −0.2 | −1.4 | −0.3 | −2.5 to +2.0 |
| 3 | Fire → Health | −3.6 | −4.4 | −4.2 | −4.0 | −6.5 to −1.6 |
| 3 | Water → Health | −6.6 | +1.3 | −5.0 | −3.1 | −6.0 to −0.3 |
| 3 | Earth → Health | +1.2 | +4.7 | +12.3 | +3.9 | +1.4 to +6.3 |
| 3 | Arcane → Health | +1.2 | +5.3 | +13.4 | +4.2 | +1.9 to +6.5 |
| 3 | Health → Mana | −2.7 | −4.2 | −10.0 | −4.1 | −6.2 to −2.1 |
| 3 | Health → Mastery | −4.1 | −5.0 | −11.6 | −5.3 | −7.3 to −3.3 |
| 3 | Mana → Mastery | −1.4 | −0.8 | −1.6 | −1.2 | −3.0 to +0.6 |

### Keep a damage rune and change its partner

Earth and Arcane unlock at level 2. They have very different uses when paired with Fire or Water than when they replace the only source of a basic ranged spell. Here we retain a basic rune, and at three points we also keep Health. Each entry is the change in team wins in percentage points when adding the named partner in place of the reference. These comparisons pool the three modes and give each eligible shop equal weight.

| Points | Reference | Wins | Other basic rune | Earth | Arcane | Mastery |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | Fire + Health | 46.6% | −7.0 | −4.1 | −5.2 | −4.4 |
| 3 | Fire + Health + Mana | 44.5% | −1.0 | +4.1 | +2.7 | −2.2 |
| 2 | Water + Health | 45.6% | −6.0 | −5.2 | −4.7 | −4.4 |
| 3 | Water + Health + Mana | 44.8% | −1.4 | −0.3 | +0.2 | −0.3 |

“Other basic rune” adds Water to a Fire build or Fire to a Water build. Bold entries clear adjustment across all exact one-point changes at that tier. Compare within each row. Changes in opportunity and remaining match time make the two tiers different populations.

### A specific late-game choice

These three-point comparisons keep two skills fixed. They show how health, mana and a second element compete for the last point. Each row uses all eligible three-point decisions across modes. The last column adjusts for the 210 possible single-point exchanges at three points.

| From | To | Before | After | Δ pp | Adjusted 95% interval |
| --- | ---: | ---: | ---: | ---: | ---: |
| Fire + Water + Health | Fire + Water + Mana | 43.4% | 39.9% | −3.6 | −11.1 to +4.0 |
| Fire + Water + Health | Fire + Health + Mana | 43.4% | 44.5% | +1.0 | −6.7 to +8.7 |
| Fire + Water + Health | Water + Health + Mana | 43.4% | 44.8% | +1.4 | −6.5 to +9.2 |
| Fire + Earth + Health | Fire + Arcane + Health | 48.6% | 47.2% | −1.4 | −8.8 to +6.1 |
| Water + Earth + Health | Water + Arcane + Health | 44.5% | 45.0% | +0.5 | −7.0 to +8.1 |
| Fire + Arcane + Health | Fire + Health + Mana | 47.2% | 44.5% | −2.7 | −10.3 to +4.8 |
| Water + Arcane + Health | Water + Health + Mana | 45.0% | 44.8% | −0.2 | −7.8 to +7.4 |
| Fire + Health + Mana | Water + Health + Mana | 44.5% | 44.8% | +0.3 | −7.6 to +8.3 |
| Fire + Health + Mana | Fire + Health + Mastery | 44.5% | 42.2% | −2.2 | −9.8 to +5.4 |
| Water + Health + Mana | Water + Health + Mastery | 44.8% | 44.5% | −0.3 | −7.2 to +6.5 |

**How to use these swaps.** Decide whether the question is about replacing a basic spell or adding a partner. Giving up Fire for Arcane when Health and Mana are the other two skills leaves the wizard with no basic projectile spell. Giving up Mana for Arcane while keeping Fire and Health unlocks Fire Explosion. Combining those decisions into a single “Arcane win rate” would obscure the difference.

## Are weapons worth picking up?

**Yes, once a weapon is in reach.** In 1,456 paired pickups the wizard was more likely to get a kill within ten seconds and their team was more likely to win. The wizard also had a greater chance of dying in that window. In these games a weapon made the next exchange more decisive. The test starts after the trip to the pickup, so it cannot tell us whether to abandon an altar to get there.

| Outcome | Keep the weapon | Empty hand | Difference | 95% interval |
| --- | ---: | ---: | ---: | ---: |
| Get a kill within 10 s | 15.66% | 9.13% | +6.52 pp | +4.63 to +8.42 |
| Die within 10 s | 17.45% | 14.22% | +3.23 pp | +1.56 to +4.90 |
| Team wins outright | 47.18% | 42.65% | +4.53 pp | +1.77 to +7.29 |
| Team match score | 51.06% | 48.87% | +2.20 pp | +0.30 to +4.10 |

Of the 1,456 comparisons, 235 ended in a win only with the weapon and 169 only without it. The rest had the same outright win indicator. The draw rate fell from 12.43% to 7.76%, so the improvement is smaller when draws count half. Across the rest of the match the pickup added an average of **0.39 kills per recipient** (95% interval +0.29 to +0.48), including kills made with spells.

### Which weapons helped?

The first two percentages in each outcome show empty hand → keep. Brackets give paired intervals in percentage points adjusted across the four weapons for each outcome. The wizard found this particular item in normal play. Differences between weapon rows include different maps, circumstances and players.

| First weapon | Pickups | Get a kill in 10 s | Change in pp [95%] | Win the match | Change in pp [95%] |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sword | 462 | 7.4 → 17.1% | +9.7 [+5.6, +13.9] | 42.0 → 46.8% | +4.8 [−1.1, +10.6] |
| Hammer | 284 | 12.0 → 22.5% | +10.6 [+3.7, +17.5] | 44.0 → 51.1% | +7.0 [+0.5, +13.6] |
| Staff | 363 | 8.5 → 12.4% | +3.9 [−0.9, +8.6] | 43.8 → 46.0% | +2.2 [−4.2, +8.6] |
| Tide Hook | 347 | 9.8 → 11.5% | +1.7 [−2.5, +6.0] | 41.2 → 45.8% | +4.6 [−3.5, +12.7] |

**Hammer and Sword** have the clearest short-term kill benefit. Hammer is the only one with a positive lower bound for team wins after the four-weapon adjustment. Its recipients already had a 12% chance of a near-term kill without the pickup. A direct Hammer versus Sword comparison would need to give each to the same player at the same instant. **Staff** can restore mana or heal, and **Tide Hook** can set up an ally's kill. This sample leaves substantial uncertainty about both. I would keep the current weapon balance and test Hammer first in a direct item swap.

### How often were they used?

The 840 zone-off matches had 4,200 wizard slots. In 401 matches at least one player picked up a weapon. **34.7% of all slots** obtained a main weapon at least once. Weapons accounted for **9.31% of all time alive**, with the unarmed Magic Wave available for the other 90.69%. The first possession usually gave the bot time for at least one swing.

| Weapon | Share of first pickups | Share of time alive | Mean first possession | Swung during first possession | Swings over all possessions |
| --- | ---: | ---: | ---: | ---: | ---: |
| Sword | 31.7% | 2.73% | 29.3 s | 81.8% | 7,711 |
| Hammer | 19.5% | 1.92% | 31.6 s | 92.6% | 3,553 |
| Staff | 24.9% | 2.47% | 31.7 s | 94.5% | 6,770 |
| Tide Hook | 23.8% | 2.20% | 26.5 s | 83.9% | 5,525 |
| Any main weapon | 100% | 9.31% | 29.7 s | 87.6% | 23,559 |

| Mode | First pickups | Slots with a pickup | Armed time alive | Kill change in 10 s | Win change [95%] |
| --- | ---: | ---: | ---: | ---: | ---: |
| Castle Charge | 319 | 22.8% | 4.4% | +4.4 pp | +3.4 pp [−0.3, +7.2] |
| Most Kills | 884 | 63.1% | 14.8% | +8.1 pp | +5.5 pp [+1.5, +9.5] |
| First to five | 253 | 18.1% | 6.8% | +3.6 pp | +2.4 pp [−3.4, +8.1] |

**Most Kills supplies 61% of the pickups** and has the clearest advantage. The pooled result describes naturally occurring pickups. The mode rows use individual 95% intervals. The other modes have many fewer opportunities. I would keep the AI's short pickup detours and avoid a blanket increase to its loot priority.

### How the pickup test works

We used 420 new paired seeds starting at 18,200,000, covering the same maps, modes, skills and team sizes as the purchase study. At the end of the first non-final tick where a living wizard holds a main weapon, the host forks the game. One branch keeps it. The other clears that wizard's main slot once, preserving the pickup's removal from the ground, offhand, position, health, cooldowns and all other players. Both branches play normally to match end, including later pickups. We fork once per eligible wizard from the unchanged control. No two players lose their weapon together. All 840 controls and 1,456 alternatives completed within the limits. The unmodified path matched 24 separate full runs in a check of the measurement code.

Kill and death chances count at least one event by any means in the next ten seconds or until match end. Swings count melee attack starts, including staff waves. Chain throws use a separate action. The bootstrapping unit for further analysis is the seed. The intervals here cluster all opportunities from both colors of the same seed. Of 420 seeds, 231 had a pickup in at least one game. The study files include the per-pickup rows and the summary by mode and weapon.

### Mastery at the shop

Receiving a weapon and spending a skill point on Mastery are different decisions. These rows compare Mastery with Health while keeping one rune at two points or two runes at three points. “Compatible” means holding a Sword, Hammer or Tide Hook when buying. Release rate counts at least one special before the next tier or match end, even if the wizard found a weapon later.

| Points | Equipment | Decisions | Special used | Health wins | Mastery wins | Δ pp | 95% interval |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | Any | 728 | 15.5% | 40.1% | 35.9% | −4.2 | −6.0 to −2.5 |
| 2 | Unarmed | 718 | 14.6% | 40.0% | 35.8% | −4.2 | −5.9 to −2.4 |
| 2 | Compatible | 8 | 96.9% | 40.6% | 28.1% | −12.5 | −26.5 to +1.5 |
| 3 | Any | 587 | 26.3% | 43.5% | 37.3% | −6.2 | −7.9 to −4.5 |
| 3 | Unarmed | 565 | 24.2% | 43.5% | 37.1% | −6.4 | −8.2 to −4.7 |
| 3 | Compatible | 19 | 92.1% | 39.5% | 40.4% | +0.9 | −6.8 to +8.6 |

These intervals cover one comparison each. The compatible subgroup is small. A Mastery purchase made at the castle can be several fights away from the first useful weapon.

## Playing the old AI

We ran 8,400 games with the zone off. Each comparison gives the installed team and its opponents the same personality lineup on both sides, then swaps colors. All competitors use the current game rules, including 4 damage per Ice Wave shard. Each row covers 840 fresh seeds on five maps, three modes and four team sizes, for 1,680 games on Normal difficulty. Different opponents reuse the same fixtures.

**Win rate** counts only outright wins. **Match score** gives half credit for a draw, so 50% is an even result. All figures below are from the installed team’s perspective.

| Opponent | W | D | L | Win rate | Score | 95% interval |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Previous game AI | 1583 | 9 | 88 | 94.2% | 94.5% | 93.4–95.6 |
| Previous traits, new decisions | 1198 | 73 | 409 | 71.3% | 73.5% | 71.4–75.6 |
| Initial settings | 869 | 123 | 688 | 51.7% | 55.4% | 53.0–57.8 |
| Individual winners | 795 | 139 | 746 | 47.3% | 51.5% | 49.2–53.7 |
| Individual refinement | 808 | 115 | 757 | 48.1% | 51.5% | 49.2–53.9 |

The first row changes both the decision tree and the profiles. The second keeps the earlier ten personality settings and supplies defaults for the seven new ones, with both teams using the updated decisions. It tests profile tuning. The last three rows use the same new decisions with earlier settings from this search. The headline comparison uses the first row. Scores from different opponents cannot be added to attribute the gain to individual changes.

### Where the advantage comes from

| Subset | Games each | Wins vs old | Score vs old | 95% interval | Score vs old traits | Score vs individual winners |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Castle Charge | 560 | 89.8% | 89.8% | 87.2–92.4 | 63.2% | 50.6% |
| Most Kills | 560 | 97.9% | 98.6% | 97.7–99.5 | 83.1% | 53.9% |
| First to five | 560 | 95.0% | 95.1% | 93.3–96.9 | 74.1% | 49.8% |
| 1v1 | 420 | 91.0% | 92.0% | 89.3–94.7 | 65.8% | 51.0% |
| 2v2 | 420 | 92.6% | 92.6% | 90.0–95.2 | 71.0% | 48.9% |
| 3v3 | 420 | 96.9% | 96.9% | 95.3–98.5 | 76.0% | 53.6% |
| 4v4 | 420 | 96.4% | 96.4% | 94.7–98.2 | 81.2% | 52.4% |
| Islands 2 | 336 | 96.1% | 96.1% | 94.1–98.2 | 75.4% | 55.8% |

Islands 2 was left out of the genetic league. The mode, size and map breakdowns overlap. Intervals group the two colors of a seed and apply to one comparison each. Gains in one mode or team size may disappear on another map or against people.

### Combat and the altar

Each cell compares the installed team with the previous game AI. These are averages per player per game, with matches weighted equally. Team size and match length both affect totals. A shorter race can end before either team spends much mana.

| Mode | Team | Kills | Damage | Runes | Charges | Deposits | Gear pickups |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Castle Charge | Installed | 2.87 | 371.73 | 69.52 | 7.35 | 6.93 | 0.33 |
| Castle Charge | Previous | 1.47 | 233.87 | 70.35 | 6.37 | 5.54 | 0.32 |
| Most Kills | Installed | 7.17 | 833.92 | 72.10 | 0.92 | 0.81 | 2.04 |
| Most Kills | Previous | 4.00 | 573.46 | 84.18 | 1.12 | 0.97 | 1.92 |
| First to five | Installed | 2.58 | 299.22 | 38.67 | 0.84 | 0.74 | 0.37 |
| First to five | Previous | 1.39 | 204.03 | 40.36 | 0.97 | 0.82 | 0.32 |

Gear pickups count equipment events, including later pickups. The weapon study separately isolates the first main-hand pickup. A single enemy defeat may also add castle energy, so charge and deposit counts alone cannot explain the winner.

### What the bots actually used

These are counts by the installed side across all five opponents in those 8,400 matches. Some actions can hit multiple units. Counts of contacts are therefore unsuitable as hit percentages. The same seed appears against several opponents. Activity is evidence that a tactic was exercised and says little by itself about whether it caused a win.

| Action | Castle Charge | Most Kills | First to five | Total |
| --- | ---: | ---: | ---: | ---: |
| Fire Bolt | 71,365 | 120,503 | 48,149 | 240,017 |
| Ice Wave | 70,890 | 85,196 | 39,875 | 195,961 |
| Fire Explosion | 7,576 | 32,053 | 1,829 | 41,458 |
| Healing Field | 3,190 | 6,141 | 60 | 9,391 |
| Hot Earth Spray | 1,306 | 5,121 | 22 | 6,449 |
| Ice Wall | 875 | 1,359 | 295 | 2,529 |
| Breach | 157 | 739 | 66 | 962 |
| Mana Crystal | 0 | 67 | 17 | 84 |
| Fire Storm | 0 | 17 | 3 | 20 |
| Fire Flower | 0 | 0 | 0 | 0 |
| Rolling Band | 15 | 51 | 0 | 66 |
| Staff orbs | 2,993 | 14,699 | 1,532 | 19,224 |
| Staff Fire | 1,067 | 5,493 | 697 | 7,257 |
| Staff Water | 1,907 | 9,123 | 831 | 11,861 |
| Staff Earth | 7 | 68 | 4 | 79 |
| Staff Arcane | 12 | 15 | 0 | 27 |
| Staff setup runes | 249 | 1,646 | 250 | 2,145 |
| Sword dash | 650 | 1,256 | 105 | 2,011 |
| Heavy Strike | 253 | 787 | 80 | 1,120 |
| Tide Hook reel | 14 | 136 | 3 | 153 |
| Tide Hook wide swing | 312 | 602 | 96 | 1,010 |
| Grass searches | 0 | 2,135 | 2,270 | 4,405 |
| Targets seen again | 585 | 4,561 | 2,911 | 8,057 |

The staff fires projectiles in real play. The shot count includes a rune already on the ground, so a setup placement is unnecessary for many attacks. Water and Fire dominate its use. A shot count is different from a hit, heal or successful blink. The activity data records these outcomes separately.

The search counters also measure different behaviors. A scout is a proactive check of a plausible hiding place. Reacquisition can follow a last sighting, a search or shared allied vision. Dividing one count by the other would give a misleading “search success” rate.

**The installed bots seldom use some spells.** It cast Fire Explosion 41,458 times and Rolling Band only 66 times across the opponent study. It never produced a Fire Flower in those games. The optional specialist lineup demonstrates the spell, but these results give no useful estimate of its value in human matches. Use the activity counters to identify missing coverage before adjusting spell strength.

### What a teammate will usually see

These are the most frequent purchases the installed personalities made without intervention. Each row covers 120 opening decisions. A later column is conditional on reaching that shop. The percentage is the frequency of that choice among those decisions. The full balance table includes options the bots rarely pick.

| Personality | Fire starts | Water starts | Most frequent pair | Most frequent triple |
| --- | ---: | ---: | ---: | ---: |
| Balanced | 110 | 10 | Fire + HP (97%) | Fire + Water + HP (60%) |
| Berserker | 110 | 10 | Fire + HP (98%) | Fire + Water + HP (59%) |
| Duelist | 110 | 10 | Fire + Arcane (78%) | Fire + Arcane + HP (88%) |
| Guardian | 0 | 120 | Water + HP (100%) | Water + HP + Mana (48%) |
| Pyromancer | 110 | 10 | Fire + HP (71%) | Fire + Arcane + HP (38%) |
| Tactician | 110 | 10 | Fire + HP (72%) | Fire + HP + Mana (72%) |
| Vanguard | 0 | 120 | Water + HP (100%) | Water + Earth + HP (84%) |

The standard opener follows the personality, with a solo Castle Charge override for Water. The bot looks again at equipment when buying later skills. Counts can vary when it returns with a different weapon. Seeing frequent purchases here does not establish their advantage.

## What changed in the AI

| Situation | What a wizard can decide now |
| --- | --- |
| An opponent vanishes in tall grass | Predict an exit from the last visible position and heading, check nearby grass outside allied sight, and stop if low on health, too far away or out of time. A patrol can inspect likely hiding spots when there is no contact to follow. A retreating bot can seek cover. Hidden players cannot be used as live targets. |
| A contested altar | Count empty slots at the real mana price, including hostile influence. Estimate regeneration, who can collect first, support, pressure on a carrier, and whether a charge can still be deposited before time runs out. An enemy takedown can add 50 energy. A full delivery adds 100 over time. Defending the pickup or fighting can be better than spending the last rune for an opponent. |
| A spare rune or Catalyst | Consider terrain, enemy movement, existing friendly runes and mana after placement. Earth traps can lead a target. A mage can keep a shot in reserve, avoid walling in a friend, or spend a Catalyst on an area spell in kill modes. Castle Charge prioritizes banking. |
| Arcane | Plan Fire Explosion backwards from a likely landing, including diagonal range. Orient Rolling Band along clear routes. A staff can use a rune already in reach, even an opponent's, or set up its own. |
| Weapon and skill choices | Evaluate complementary skills, weapon availability, mastery and health or mana. Check actual charge duration and special cooldowns. Evaluate sword dash routes, Heavy Strike, Tide Hook with a chain or its wide swing without one. A staff aims elemental shots and can help allies. |
| Avoidance and recovery | Respond to visible cues, avoid firing Ice Wave into a blocking ice wall when trying to hit the player behind it, and break stalemates when a shrinking zone separates opponents. |

### What gameplay review changed

The headless host records decisions and contacts at fixed ticks. A second run with the same map, seed, rosters and game renderer lets us watch the moves in context. This section describes earlier builds and mixed rules, including kill modes with a closing zone. These tests explain the changes to the controller. They are separate from the zone-off balance results.

* **An opponent waits in the grass.** One early patrol kept visiting an empty spawn. A very aggressive search beat that script but gave up too much in regular team play. The chosen rule preserves early altar work and reduces its priority in solo Most Kills after the second level. In 1,400 scripted duels its score was 64.3% versus 50.3% for the previous rule. In a separate 3,584-game check against that controller on Twinlane Grass, the result was 50.1% (95% interval 49.4–50.9). This fixed an exploitable pattern with no clear overall change there.
* **A wizard refuses a fight it can win.** Footage showed repeated retreats from an unarmed opponent even with a counterattack ready. Allowing the wizard to turn and attack improved the score against spawn camping from 61.9% to 74.8% in the pressure tests. The test across five scripted styles improved from 61.3% to 66.1%.
* **An Earth user stops dealing ranged damage.** It was spending newly regenerated mana on isolated traps. An intermediate fix that budgeted a shot improved outright wins after a two-point shop by 22.8 pp with Fire + Earth and 7.3 pp with Water + Earth in a 9,306-game confirmation. Additional trials supported keeping mana for two casts while aiming traps up to two tiles ahead. That rule preserves traps for ambushes and defense. These gains compare two ways to pilot the same loadout.
* **Players outlive the final circle.** Two duels on U-turn were still running after a simulated hour. The bots had safe tiles on opposite banks. A short storm detour now requires a viable route, enough health to pay for it and a safe way back into the zone. Another replay showed an attacker healing the wall that pinned its opponent. The bot now accounts for the blocking wall, including when a target overlaps it. All 2,688 targeted follow-up races ended before their limits.
* **Both players wait on land.** The combined team search turned up one more stall on Islands. Two wounded wizards were in range but had no useful shot. They stayed put for the rest of a simulated hour at 1–0. A wizard with almost full mana can now step closer after 12 seconds without progress against a stationary target. The less healthy wizard waits 24 seconds. The comparison clip shows the match ending after 345 seconds with the initial fix. The released controller also passed that test, finishing in 417 seconds. The change affected 35 of 1,800 other races, all 1v1, cutting their average duration from 265 to 247 seconds. All 1,800 races finished with both rules.
* **A wizard stands on a vase.** On U-turn, Blue could fire from a walkable vase while Red rejected every return shot because of the cover. At 237 seconds Red was down to 28 HP with a full mana bar. If Red has no direct attack, it now checks for breakable cover under a stationary opponent. In the revised replay, Red landed three bolts by 224 seconds. Breaking the vase also gave Blue a healing potion. A separate test checks that a vase in an ice wall still blocks the Water attack.

## Training and selection

The genetic search used Castle Charge without a zone and included kill modes with a closing zone. Seven named personalities retain their identities through trait bounds. The catalog now has 17 parameters per personality. The new parameters govern Arcane, mastery, health, mana, grass search, contesting pickups and staff use. Older ten-parameter files still load with defaults for the extra fields.

| Phase | Simulated matches | Selection criterion |
| --- | ---: | --- |
| Two pilot leagues and their selections | 102,536 | Explore viable decisions before the main training run |
| Individual league, 32 generations | 802,816 | 32 candidates per personality, 56 paired fixtures per candidate and generation |
| Individual comparison on fresh seeds | 161,280 | 16 candidates per personality, 720 pairs each |
| Individual refinement and selection | 191,744 | 12 generations and a new comparison of eight finalists per personality |
| Team search, three populations | 967,680 | 24 generations, a separate five with more specialists, then six from the two leading teams |
| Team selection | 197,568 | 14 catalogs, 7,056 fresh paired fixtures per catalog |
| Final comparison | 47,040 | Incumbent and the four best other teams, each on 4,704 new paired fixtures |

The 2,470,664 training and selection matches include early controllers. Tactics changed after replay review. We repeated the five-team comparison and qualification after reviewing vase cover. The totals count only the last pass of each. The main no-zone comparison, purchase and weapon tests use the corrected AI. In the first individual league a 300-second cap made some races count as draws. Later comparisons allowed 1,200 seconds. Using separate matches after training avoids treating the winners' selection scores as forecasts.

The individual objective uses 74% result, 22% bounded team margin and 4% personal kills minus deaths with a small stall penalty. Some apparent individual improvements worked poorly in larger teams. In a separate 53,760-game comparison with four opponents, the refined group scored just 48.69% against its immediate predecessor (95% interval 47.99–49.39) and under 48% in 3v3 and 4v4.

That prompted a second optimization over **whole catalogs**. Each block gives every role every team seat across the three modes and four team sizes, in both colors. It varies opponents, difficulty and map. The team objective uses 84% match result and 16% bounded objective margin. All members receive the same reward. This rewards letting a teammate collect a charge or finish a kill when that helps the team. Promotion requires a further test against the incumbent on separate seeds.

### Why this lineup was installed

The 14-team comparison had a narrow leader at 51.24% match score. A different team won the five-way comparison with **51.52%** across its 9,408 games. That lineup won again when we repeated selection after fixing vase cover. All 47,040 games in the last comparison finished. Across 1,212,288 team training and selection matches, 10 races hit the safety cap on earlier versions. Replaying all ten matchups on the corrected controller resolved them.

For the final qualification, the selected team then played the individual selection on 16,128 fresh seeds, swapping colors. Each mode, size and training map had equal weight. The new lineup won **15,527**, drew **2,304** and lost **14,425**. That is **48.14% outright wins and 51.71% match score** (95% interval 51.19–52.23). None hit the limit. These were mixed-rule games with the zone enabled in kill modes.

| Qualification | Games | Match score | 95% interval adjusted across seven checks |
| --- | ---: | ---: | ---: |
| Castle Charge | 10,752 | 50.10% | 48.84–51.37 |
| Most Kills | 10,752 | 54.79% | 53.64–55.94 |
| First to five | 10,752 | 50.23% | 48.95–51.51 |
| 1v1 | 8,064 | 49.24% | 47.90–50.58 |
| 2v2 | 8,064 | 49.86% | 48.41–51.30 |
| 3v3 | 8,064 | 53.73% | 52.28–55.18 |
| 4v4 | 8,064 | 54.01% | 52.55–55.47 |

The mode and size rows describe the same games. The overall interval cleared 50% and no mode or size showed a conclusive regression across the seven checks. Gains concentrated in 3v3, 4v4 and Most Kills. There is still a plausible small cost in duels. This comparison selects a single lineup for all sizes. The zone-off comparison earlier in this report evaluates how well it transfers.

### A roster for testing rare spells

A separate experimental profile file favors control, longer combos, staff shots and mastery. It makes unusual decisions easy to observe. It changes several traits together, so its score cannot identify the effect of any single spell.

Against the first individual selection in 16,800 matches it scored **44.6% overall** (95% interval 43.9–45.4). It was close to even in Most Kills and reached 56.3% in 4v4 there, but dropped to 30.6% in 4v4 Castle Charge. It cast every spell, including 751 Fire Flowers, 954 Breaches and 4,677 Rolling Bands. This is a useful sparring partner when testing those spells. The downloadable study includes `profiles/specialists.json` as an optional preset.

## How to read the experiments

### Whose win chance changes?

One wizard makes a different purchase. We measure **the chance their team wins the match outright**, including draws and unfinished races in the denominator. A gain of 5 percentage points (pp) takes a 40% chance to 45%. In training and in comparisons with earlier bots, **match score** counts a win as 1, a draw as ½ and a loss as 0. Both measures are available in the data. In particular a policy can turn losses into draws and improve score without winning more often.

Every normal match starts with an adaptive bot in the first seat. We play through to the first actual purchase at each point count, then try **every legal full loadout** from the same state. Only this wizard changes. The seed, sides, earlier purchases, weapon in hand, clock, score and other players are fixed at that instant. Everyone responds to the new situation from then on. One branch keeps the bot free to shop normally. Another locks a particular loadout while the castle offers that many points. At the next point count it shops normally again. This isolates an opening decision from a second or third purchase. It allows effects through subsequent combat, levels, purchases and choices by other players.

* Level 1 allows Fire, Water or Weapon Mastery. Earth, Arcane and the two stat upgrades unlock at level 2. Catalyst comes free. A player can refund everything and switch elements.
* At level 2 the options are all 21 distinct pairs, including the three pairs without a rune. Level 3 or higher gives three points, with 35 distinct triples. “Late” means shopping at three points. Check the clock filters to distinguish an early level 3 from a last-minute upgrade.
* A winning team may be much more likely to earn points and survive a trip home. The correct comparison is **between choices at the same shop**. The late control can already have a strong lead. Subtracting the rate of players still on one point from the win rate of those with three would credit the build for progress made before they bought it. Control pick rates and win rates among bots who naturally preferred a build are descriptive only.
* A castle level can be earned while a player is away. Some players reach the three-point shop without ever spending two. The two-point comparison only includes actual two-point shoppers. The third-point comparison includes the players who skipped that visit. An eligible trial does not guarantee time to use its purchase.

### Opponents and samples

The main study uses Normal bots on Twinlane, Twinlane Grass, U-turn, Islands and Islands 2 in 1v1 through 4v4. Each of the 60 combinations of mode, map and size has seven different seeds, one per focal personality. Other seats use seeded draws from the seven personalities and may repeat. Each seed is played from both sides with the same rosters, including the focal wizard. This gives **420 seed pairs and 840 adaptive controls**. Branches share match starts and do not multiply the independent sample size. Islands 2 was left out of the genetic league.

**The closing zone is off in every balance and weapon test.** Castle Charge and Most Kills run for up to 300 seconds. First to five kills has a 1,200-second safety limit. Castle Charge always plays without a zone. The two kill modes use the explicit `--no-zone` option.

For speed, a local test driver branches the simulation process at the shop, before the purchase. It keeps the untouched control running for later shops. Across 8,905 checks including earlier pilots and both balance variants, the saved match results matched separate runs from tick zero, down to individual player counters. The [standard trial tool](../tools/bot_balance.py) can reproduce the design by replaying from tick zero without the local driver. It checks earlier purchases and the wizard's state at the shop. All gameplay uses the host's fixed simulation step. Actual rendered play was reviewed separately.

### How much confidence to put in small gaps

The comparison unit is an eligible **decision**. Rates and changes are rounded separately, so a displayed difference can vary slightly from the difference between the displayed rates. For two builds we subtract the outcomes at each decision, then average the differences. Both colors sharing a seed are a single cluster for uncertainty, even when only one color reached the shop. The CSVs include approximate two-sided 95% normal intervals with a finite cluster-count correction. An empty interval means there were too few independent observations or no measured variation. It does not imply perfect certainty.

* The full loadout tables bold changes against the adaptive control only when the interval excludes zero after a Bonferroni correction across the 3, 21 or 35 choices for that mode and tier. A comparison between two builds needs the paired difference between those builds.
* A one-point replacement holds the other skills fixed. Pooled replacements first average over the legal shared sets within each decision, weighting each set equally. Sets where one option has no elemental rune can distort the comparison. The `both_have_runes` rows exclude them when that makes a difference. `swap_details.csv` shows each exact replacement.
* The equipment breakdown compares Mastery with Health or Mana across the same elemental skills, first within the decision and then by weapon held at the shop. At three points it also compares Mastery against Mana while keeping Health and a rune. A wizard can gain or lose the weapon later. The table records the probability of releasing a special during that tier and the win difference over the whole match. Family intervals cover up to 140 comparisons.
* A pairing effect asks how much the value of the **same swap** changes with a different partner rune. `interactions.csv` calculates both differences within each decision. With three points it also averages over all legal shared third skills. Family intervals cover 21 pooled swaps, up to 210 exact swaps or 60 partner tests per group.
* The map, team size, weapon, personality, lead and purchase-time filters are exploratory. Testing every crossover at once would produce many false leads. Highlighted values in different modes or subgroups need separate confirmation. Error bars describe variation in the match fixtures. They do not measure how well bots approximate human tactics.

### Unfinished races and limitations

Three of 39,193 purchase simulations reached the first-to-five safety limit. All three involved forcing a build without an elemental rune. Red took Mastery alone at seed 17000056, and Health + Mana or Health + Mastery at seed 17000313. No adaptive purchase control reached the limit. The old-damage opening controls and all weapon branches finished.

One of 8,400 zone-off AI comparison games also hit the limit. In the Twinlane duel at seed 16200622, the old Berserker led the new one 3–2. The two were near opposite ends of the map with full mana at both 601 and 1,200 seconds. Extending the same game to an hour still gave 3–2. Repeating the seed with both wizards on the installed controller produced a winner after 319 seconds. **A passive opponent can still draw out a zone-off race.** The reported results count this unfinished game as a draw. Reclassifying that one match as a loss would move the overall score against the old AI by only 0.03 pp.

These experiments test local gameplay at a fixed simulation step. They do not measure human aim, communication, network latency or player enjoyment. They also cannot establish the value of tactics that the installed bots rarely try. The no-zone comparisons used fresh scenarios after profile selection. The genetic search included the closing zone in kill modes, so the installed profiles serve both rule sets.

## Build and verification

The installed catalog is `assets/bot_profiles.json`. The host reads it for local games and network matches. A running host needs to restart to load the new code and profiles. The seven personalities share the same controller. One catalog covers all game modes. The game retains the player's normal costs, level requirements, cooldowns and visibility rules for bots.

* The menu changed while the study ran. After rebuilding, I replayed all 840 adaptive matches from tick zero on the latest executable. All 840 matched the saved control results, including the decision logs, scores, timing and player counters recorded by the study. The winning profile file matched the source asset and the copy in the build. All **11 CTest targets passed**, including bot tactics, shop interventions, legacy profile loading, map and spell rules.
* The Ice Wave change is **6 → 4 HP per shard**, rounding 6 × 0.66 to the closest whole HP. Five hits can deal 20 instead of 30. Healing an ice wall still starts at 6 per shard. The gameplay test checks actual hits and connected wall healing.
* The comparison executable allows two controllers to play in one host. Checks against full runs covered both team colors. The purchase and weapon studies use the same host simulation with independent continuations after the decision. Replays use the game's renderer.
* A local CPU test covered 120 zone-off games on the five maps in Castle Charge and Most Kills, 40 per size. The numbers below measure CPU time on the host simulation thread per tick for **all bots together**. There is no rendering or network traffic in this measurement. Other matches ran on the machine at the same time. It does not predict client frame rate.

| Teams | Ticks | Average AI | AI at 99th percentile | Full simulation at 99th percentile |
| --- | ---: | ---: | ---: | ---: |
| 1v1 | 720,000 | 0.007 ms | 0.095 ms | 0.114 ms |
| 2v2 | 714,458 | 0.014 ms | 0.146 ms | 0.185 ms |
| 4v4 | 700,999 | 0.030 ms | 0.248 ms | 0.317 ms |

In 4v4, 106 AI ticks exceeded one millisecond. The slowest took 4.97 ms, within a 60 Hz simulation step of 16.67 ms. Thread CPU time excludes time waiting for the operating system to schedule the game.

## All loadouts

Each cell gives the chance the focal team won outright when the wizard chose that build. “Adaptive” is the installed controller deciding normally. **Δ pp** compares the row with adaptive shopping from the same decision. A bold difference clears the 95% threshold after adjustment across the fixed choices in that mode and tier. A dash in the adaptive row indicates the reference itself. The tables list the exact same builds for each mode, even when some are rare.

Castle means Castle Charge, Kills means Most Kills and Race 5 means first to five kills. Mastery means Weapon Mastery. Choosing a combination with no elemental rune is legal. The bot retains its basic attack and can still use items and a Catalyst. Team composition and allies' runes can affect what the wizard does with these resources.

The offline explorer in the study package can also compare two fixed loadouts on matching decisions. The [castle trial guide](../docs/bots.md#castle-trials) describes how to repeat the measurement.

### Opening

Eligible decisions in column order were 280 / 280 / 280.

| Skills | Castle | Δ pp | Kills | Δ pp | Race 5 | Δ pp |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Adaptive | 46.8% | — | 37.5% | — | 51.1% | — |
| Fire | 41.8% | -5.0 | 38.2% | +0.7 | 55.7% | +4.6 |
| Water | 47.5% | +0.7 | 31.1% | -6.4 | 41.8% | **-9.3** |
| Mastery | 18.9% | **-27.9** | 17.9% | **-19.6** | 16.4% | **-34.6** |

### Second point

Eligible decisions in column order were 203 / 278 / 247.

| Skills | Castle | Δ pp | Kills | Δ pp | Race 5 | Δ pp |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Adaptive | 45.8% | — | 37.1% | — | 54.3% | — |
| Fire + Water | 41.9% | -3.9 | 28.8% | -8.3 | 49.8% | -4.5 |
| Fire + Earth | 45.8% | 0.0 | 36.3% | -0.7 | 46.6% | -7.7 |
| Fire + Arcane | 42.9% | -3.0 | 35.3% | -1.8 | 47.0% | -7.3 |
| Fire + Health | 50.7% | +4.9 | 36.7% | -0.4 | 54.3% | 0.0 |
| Fire + Mana | 43.3% | -2.5 | 32.0% | -5.0 | 49.4% | -4.9 |
| Fire + Mastery | 49.3% | +3.4 | 33.8% | -3.2 | 45.7% | -8.5 |
| Water + Earth | 49.3% | +3.4 | 33.8% | -3.2 | 40.5% | **-13.8** |
| Water + Arcane | 49.8% | +3.9 | 28.4% | -8.6 | 47.8% | -6.5 |
| Water + Health | 49.8% | +3.9 | 33.5% | -3.6 | 55.9% | +1.6 |
| Water + Mana | 47.3% | +1.5 | 32.0% | -5.0 | 40.1% | **-14.2** |
| Water + Mastery | 50.2% | +4.4 | 29.5% | -7.6 | 47.0% | -7.3 |
| Earth + Arcane | 40.4% | -5.4 | 22.3% | **-14.7** | 28.3% | **-25.9** |
| Earth + Health | 43.3% | -2.5 | 27.3% | -9.7 | 34.4% | **-19.8** |
| Earth + Mana | 43.3% | -2.5 | 23.4% | **-13.7** | 28.3% | **-25.9** |
| Earth + Mastery | 39.9% | -5.9 | 20.5% | **-16.5** | 25.9% | **-28.3** |
| Arcane + Health | 42.9% | -3.0 | 25.5% | **-11.5** | 36.0% | **-18.2** |
| Arcane + Mana | 42.4% | -3.4 | 26.3% | -10.8 | 33.2% | **-21.1** |
| Arcane + Mastery | 42.4% | -3.4 | 25.2% | **-11.9** | 32.0% | **-22.3** |
| Health + Mana | 35.5% | -10.3 | 13.3% | **-23.7** | 22.3% | **-32.0** |
| Health + Mastery | 33.5% | **-12.3** | 14.0% | **-23.0** | 22.3% | **-32.0** |
| Mana + Mastery | 31.0% | **-14.8** | 10.4% | **-26.6** | 17.8% | **-36.4** |

### Third point

Eligible decisions in column order were 278 / 245 / 64.

| Skills | Castle | Δ pp | Kills | Δ pp | Race 5 | Δ pp |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Adaptive | 46.8% | — | 39.2% | — | 64.1% | — |
| Fire + Water + Earth | 49.3% | +2.5 | 29.0% | -10.2 | 45.3% | -18.8 |
| Fire + Water + Arcane | 47.1% | +0.4 | 29.4% | -9.8 | 48.4% | -15.6 |
| Fire + Water + Health | 46.8% | 0.0 | 32.2% | -6.9 | 71.9% | +7.8 |
| Fire + Water + Mana | 45.3% | -1.4 | 31.0% | -8.2 | 50.0% | -14.1 |
| Fire + Water + Mastery | 46.4% | -0.4 | 28.2% | -11.0 | 45.3% | -18.8 |
| Fire + Earth + Arcane | 45.7% | -1.1 | 32.7% | -6.5 | 40.6% | **-23.4** |
| Fire + Earth + Health | 48.6% | +1.8 | 44.5% | +5.3 | 64.1% | 0.0 |
| Fire + Earth + Mana | 49.3% | +2.5 | 36.7% | -2.4 | 45.3% | -18.8 |
| Fire + Earth + Mastery | 44.2% | -2.5 | 35.1% | -4.1 | 42.2% | **-21.9** |
| Fire + Arcane + Health | 50.4% | +3.6 | 41.6% | +2.4 | 54.7% | -9.4 |
| Fire + Arcane + Mana | 42.8% | -4.0 | 35.1% | -4.1 | 43.8% | -20.3 |
| Fire + Arcane + Mastery | 43.2% | -3.6 | 33.5% | -5.7 | 45.3% | -18.8 |
| Fire + Health + Mana | 46.4% | -0.4 | 36.7% | -2.4 | 65.6% | +1.6 |
| Fire + Health + Mastery | 46.0% | -0.7 | 33.9% | -5.3 | 57.8% | -6.2 |
| Fire + Mana + Mastery | 44.2% | -2.5 | 37.6% | -1.6 | 54.7% | -9.4 |
| Water + Earth + Arcane | 46.4% | -0.4 | 23.3% | **-15.9** | 42.2% | -21.9 |
| Water + Earth + Health | 50.4% | +3.6 | 33.9% | -5.3 | 59.4% | -4.7 |
| Water + Earth + Mana | 48.6% | +1.8 | 30.6% | -8.6 | 53.1% | -10.9 |
| Water + Earth + Mastery | 48.2% | +1.4 | 30.2% | -9.0 | 42.2% | -21.9 |
| Water + Arcane + Health | 51.1% | +4.3 | 34.3% | -4.9 | 59.4% | -4.7 |
| Water + Arcane + Mana | 49.6% | +2.9 | 28.2% | **-11.0** | 48.4% | -15.6 |
| Water + Arcane + Mastery | 47.1% | +0.4 | 28.2% | **-11.0** | 51.6% | -12.5 |
| Water + Health + Mana | 50.4% | +3.6 | 35.5% | -3.7 | 56.2% | -7.8 |
| Water + Health + Mastery | 51.1% | +4.3 | 34.3% | -4.9 | 54.7% | -9.4 |
| Water + Mana + Mastery | 46.8% | 0.0 | 24.9% | **-14.3** | 48.4% | -15.6 |
| Earth + Arcane + Health | 42.8% | -4.0 | 21.6% | **-17.6** | 29.7% | **-34.4** |
| Earth + Arcane + Mana | 37.8% | -9.0 | 17.6% | **-21.6** | 25.0% | **-39.1** |
| Earth + Arcane + Mastery | 32.7% | **-14.0** | 19.2% | **-20.0** | 23.4% | **-40.6** |
| Earth + Health + Mana | 32.4% | **-14.4** | 22.0% | **-17.1** | 28.1% | **-35.9** |
| Earth + Health + Mastery | 31.7% | **-15.1** | 21.2% | **-18.0** | 31.2% | **-32.8** |
| Earth + Mana + Mastery | 30.9% | **-15.8** | 17.6% | **-21.6** | 23.4% | **-40.6** |
| Arcane + Health + Mana | 36.7% | -10.1 | 22.9% | **-16.3** | 21.9% | **-42.2** |
| Arcane + Health + Mastery | 34.2% | **-12.6** | 24.9% | **-14.3** | 28.1% | **-35.9** |
| Arcane + Mana + Mastery | 30.6% | **-16.2** | 20.8% | **-18.4** | 18.8% | **-45.3** |
| Health + Mana + Mastery | 18.7% | **-28.1** | 14.7% | **-24.5** | 15.6% | **-48.4** |
