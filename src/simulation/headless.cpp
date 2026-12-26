#include "simulation/headless.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/game_app.h"
#include "gameplay/rune_rules.h"

namespace {
using Json = nlohmann::json;
namespace fs = std::filesystem;

struct TrialTeam {
    std::vector<std::string> slots;
    std::string label;
};

struct Options {
    std::string map = "twinlane", mode = "castle", profiles, red = "balanced", blue = "guardian";
    std::string results = "-", trace;
    TrialTeam red_loadout, blue_loadout;
    int seconds = 300, matches = 1, kills = 5, team_size = 1, trace_hz = 1;
    uint32_t seed = 1;
    bool zone = true;
    ai::Skill skill = ai::Skill::Normal;
};

uint32_t Number(const std::string& value, uint32_t low, uint32_t high) {
    uint32_t n = 0;
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, n);
    if (parsed.ec != std::errc{} || parsed.ptr != end || n < low || n > high) {
        throw std::invalid_argument("Expected an integer in [" + std::to_string(low) + ", " + std::to_string(high) + "], got " + value);
    }
    return n;
}

std::string TrialLoadout(const std::string& value) {
    std::string keys;
    for (char c : std::string("FWEAHMK")) {
        if (value.find(c) != std::string::npos) keys += c;
    }
    if (keys.empty() || keys.size() != value.size() || keys.size() > 3 ||
        (keys.size() == 1 && keys.find_first_not_of("FWK") != std::string::npos))
        throw std::invalid_argument("Invalid castle loadout " + value);
    return keys;
}

// Seat order follows --red / --blue, including replicated profiles.
// Omitted seats (or a '-' between fixed seats) keep adaptive purchases.
TrialTeam TrialLoadouts(const std::string& value) {
    TrialTeam team;
    size_t pos = 0;
    do {
        const auto comma = value.find(',', pos);
        const auto part = value.substr(pos, comma - pos);
        const auto keys = part == "-" ? std::string{} : TrialLoadout(part);
        team.slots.push_back(keys);
        if (!team.label.empty()) team.label += ',';
        team.label += keys.empty() ? "-" : keys;
        if (comma == std::string::npos) break;
        pos = comma + 1;
    } while (true);
    return team;
}

Options Parse(int argc, char** argv) {
    Options opts;
    for (int i = 1; i < argc; ++i) {
        const std::string key = argv[i];
        if (key == "--headless") continue;
        if (key == "--no-zone") { opts.zone = false; continue; }
        if (++i == argc) throw std::invalid_argument("Missing value for " + key);
        const std::string value = argv[i];
        if (key == "--map") opts.map = value;
        else if (key == "--mode") opts.mode = value;
        else if (key == "--seed") opts.seed = Number(value, 0, UINT32_MAX);
        else if (key == "--matches") opts.matches = Number(value, 1, 100000);
        else if (key == "--seconds") opts.seconds = Number(value, 1, 7200);
        else if (key == "--target-kills") opts.kills = Number(value, 1, 9999);
        else if (key == "--team-size") opts.team_size = Number(value, 1, ai::kMaxBots / 2);
        else if (key == "--bot-a" || key == "--red") opts.red = value;
        else if (key == "--bot-b" || key == "--blue") opts.blue = value;
        else if (key == "--red-loadout") opts.red_loadout = TrialLoadouts(value);
        else if (key == "--blue-loadout") opts.blue_loadout = TrialLoadouts(value);
        else if (key == "--profiles") opts.profiles = value;
        else if (key == "--results") opts.results = value;
        else if (key == "--trace") opts.trace = value;
        else if (key == "--trace-hz") opts.trace_hz = Number(value, 1, 60);
        else if (key == "--difficulty" && value == "hard") opts.skill = ai::Skill::Hard;
        else if (key == "--difficulty" && value == "normal") opts.skill = ai::Skill::Normal;
        else if (key == "--difficulty" && value == "easy") opts.skill = ai::Skill::Easy;
        else throw std::invalid_argument("Unknown option or value " + key + " " + value);
    }
    if (opts.mode != "castle" && opts.mode != "kills" && opts.mode != "best") throw std::invalid_argument("Unknown mode " + opts.mode);
    if (opts.trace == "-") throw std::invalid_argument("Use a file path for --trace");
    return opts;
}

fs::path LocalFile(const fs::path& path) {
    return fs::exists(path) ? path : fs::path(GetApplicationDirectory()) / path;
}

fs::path ResolveMap(const std::string& name) {
    for (const auto& candidate : {fs::path("assets/maps") / name, fs::path("assets/maps") / (name + ".png"), fs::path(name)}) {
        const auto path = LocalFile(candidate);
        if (fs::is_regular_file(path) || (fs::is_directory(path) && fs::is_directory(path / "exports"))) return path;
    }
    throw std::invalid_argument("Map not found " + name);
}

void CheckOutputs(const Options& opts, const fs::path& profiles, const fs::path& map) {
    std::vector<fs::path> paths{profiles, map};
    for (const auto& output : {opts.trace, opts.results}) {
        if (output.empty() || output == "-") continue;
        for (const auto& input : paths) {
            if (fs::weakly_canonical(fs::absolute(output)) == fs::weakly_canonical(fs::absolute(input)) ||
                (fs::exists(output) && fs::exists(input) && fs::equivalent(input, output))) {
                throw std::invalid_argument("Use separate paths for profiles, map, trace and results");
            }
        }
        paths.emplace_back(output);
    }
}

void AddTeam(std::vector<ai::BotSlot>& bots, int team, const std::string& names, const Options& opts,
             const std::vector<ai::Profile>& profiles) {
    const auto first = bots.size();
    size_t pos = 0;
    do {
        const auto comma = names.find(',', pos);
        const auto name = names.substr(pos, comma - pos);
        const int index = ai::ProfileIndex(profiles, name);
        const int count = names.find(',') == std::string::npos ? opts.team_size : 1;
        for (int i = 0; i < count; ++i) bots.push_back({team, index, opts.skill});
        if (bots.size() > ai::kMaxBots) throw std::invalid_argument("Up to 8 bots can play in a match");
        if (comma == std::string::npos) break;
        pos = comma + 1;
    } while (true);

    const auto& trials = team == Constants::kTeamRed ? opts.red_loadout.slots : opts.blue_loadout.slots;
    if (trials.size() > bots.size() - first) throw std::invalid_argument("More loadouts than team members");
    for (size_t i = 0; i < trials.size(); ++i) bots[first + i].trial_loadout = trials[i];
}

const char* Side(int team) {
    return team == Constants::kTeamRed ? "red" : team == Constants::kTeamBlue ? "blue" : "draw";
}

double Round(double value) { return std::round(value * 100.0) / 100.0; }

void RecordTeams(Json& entry, const GameState& state) {
    for (const auto& castle : state.castles) {
        const int kills = castle.team == Constants::kTeamRed ? state.match.red_team_kills : state.match.blue_team_kills;
        entry[Side(castle.team)] = {{"level", castle.level}, {"energy", Round(castle.total_energy)}, {"kills", kills}};
    }
}

Json Telemetry(const GameState& state, const ai::BotDirector& bots, bool trace) {
    Json players = Json::array();
    for (const auto& b : bots.Bots()) {
        const auto& p = state.players.at(b.id - ai::kBotIdBase);
        const auto& m = b.metrics;
        Json entry = {{"team", Side(p.team)}, {"id", p.id}, {"profile", b.traits.name}, {"kills", p.kills},
                      {"castle_energy", Round(p.castle_energy)}, {"charges", m.charges}, {"deposits", m.deposits},
                      {"damage", m.damage}, {"deaths", m.deaths}, {"skills", ai::CastleSkills(p)}};
        if (trace) {
            const auto waypoint = b.waypoint < b.path.size() ? b.path[b.waypoint] : b.goal.point;
            entry.update({{"position", {Round(p.pos.x / state.map.cell_size), Round(p.pos.y / state.map.cell_size)}},
                          {"goal", {Round(b.goal.point.x / state.map.cell_size), Round(b.goal.point.y / state.map.cell_size)}},
                          {"waypoint", {Round(waypoint.x / state.map.cell_size), Round(waypoint.y / state.map.cell_size)}},
                          {"velocity", {Round(p.vel.x), Round(p.vel.y)}}, {"focus", b.focus},
                          {"combo", bots.PlannedSpell(b, state.match.elapsed_seconds)},
                          {"alive", p.alive}, {"loadout", p.rune_slots}, {"target", b.goal.target},
                          {"stuck_seconds", Round(m.stuck_seconds)},
                          {"immobilized_seconds", Round(m.immobilized_seconds)},
                          {"hp", p.hp}, {"mana", Round(p.mana)}, {"weapon", p.weapon_slots[0]},
                          {"offhand", p.weapon_slots[1]}, {"charging", Round(p.mastery_charge_seconds)},
                          {"mastery_cd", Round(p.mastery_cooldown_remaining)}, {"hidden", p.NotVisibleTo(1 - p.team)},
                          {"carrying", GetPlayerRuneChargeCount(p, RuneType::Catalyst)},
                          {"task", ai::TaskName(b.goal.task)}, {"role", ai::RoleName(b.role)}});
        } else {
            entry["purchases"] = Json::array();
            for (const auto& buy : m.purchases) {
                entry["purchases"].push_back({{"tick", buy.tick}, {"skills", buy.skills}, {"weapon", buy.weapon},
                                              {"energy_lead", Round(buy.energy_lead)}, {"kill_lead", buy.kill_lead},
                                              {"hp", buy.hp}, {"mana", Round(buy.mana)}, {"kills", buy.kills},
                                              {"deaths", buy.deaths}, {"deposits", buy.deposits}, {"damage", buy.damage},
                                              {"taken", buy.taken}, {"mastery", buy.mastery}, {"staff", buy.staff},
                                              {"spells", buy.spells}});
            }
            entry.update({{"role_ticks", m.role_ticks}, {"task_ticks", m.task_ticks}, {"role_changes", m.role_changes},
                          {"mastery", m.mastery}, {"staff", m.staff}, {"tactics", m.tactics},
                          {"damage_taken", m.taken}, {"damage_by_source", m.damage_by_source}, {"spells", m.spells},
                          {"melee_hits", m.melee_hits}, {"swings", m.swings}, {"equipment_pickups", m.pickups},
                          {"field_hp", m.field_hp}, {"allied_field_hp", m.allied_field_hp},
                          {"field_buffs", m.field_buffs}, {"allied_field_buffs", m.allied_field_buffs},
                          {"potions", m.potions}, {"control_runes", m.control_runes}, {"altar_runes", m.altar_runes},
                          {"grapples", m.grapples}, {"dodges", m.dodges}, {"runes", m.rune_casts}, {"mana_spent", Round(m.mana_spent)},
                          {"tiles_moved", Round(m.distance / state.map.cell_size)}, {"stuck_seconds", Round(m.stuck_seconds)},
                          {"immobilized_seconds", Round(m.immobilized_seconds)}, {"paths", m.replans}, {"loadout", p.rune_slots}});
        }
        players.push_back(std::move(entry));
    }
    return players;
}
}  // namespace

int HeadlessRunner::Run(int argc, char** argv) {
    try {
        for (int i = 1; i < argc; ++i) {
            if (std::string_view(argv[i]) != "--help") continue;
            std::cout << R"(Rune Arena headless matches
  --map twinlane|default|islands|PATH   --mode castle|kills|best
  --red NAME[,NAME...]   --blue NAME[,NAME...]   --team-size 1..4
  --red-loadout KEYS[,KEYS...]   --blue-loadout KEYS[,KEYS...]
      Each entry fixes one bot only at that number of skill points. Use - to skip a seat.
      F Fire, W Water, E Earth, A Arcane, H Health, M Mana, K Weapon Mastery
  --bot-a NAME   --bot-b NAME   (aliases for red and blue)
  --difficulty easy|normal|hard    --profiles FILE
  --matches N    --seed N    --seconds N    --target-kills N    --no-zone
  --results FILE (default stdout)    --trace FILE (JSON lines)    --trace-hz 1..60 (default 1)
)";
            return 0;
        }
        SetTraceLogLevel(LOG_NONE);
        const Options opts = Parse(argc, argv);
        GameApp app(false, true);
        app.InitializeHeadlessAssets();
        const fs::path profiles = opts.profiles.empty() ? LocalFile("assets/bot_profiles.json") : fs::path(opts.profiles);
        const auto map_path = ResolveMap(opts.map);
        CheckOutputs(opts, profiles, map_path);
        app.bot_profiles_ = ai::LoadProfiles(profiles.string());
        AddTeam(app.bot_slots_, Constants::kTeamRed, opts.red, opts, app.bot_profiles_);
        AddTeam(app.bot_slots_, Constants::kTeamBlue, opts.blue, opts, app.bot_profiles_);
        app.lobby_mode_type_ = opts.mode == "castle" ? MatchModeType::CastleCharge :
                               opts.mode == "best" ? MatchModeType::BestOfKills : MatchModeType::MostKillsTimed;
        app.lobby_round_time_seconds_ = opts.seconds;
        app.lobby_best_of_target_kills_ = opts.kills;
        app.lobby_zone_enabled_ = opts.zone;
        MapData map;
        if (!app.map_loader_.Load(map_path.string(), &app.objects_database_, map)) {
            throw std::runtime_error("Cannot load map " + opts.map);
        }
        std::ofstream trace, file;
        std::ostream& output = opts.results == "-" ? std::cout : file;
        const int hz = int(1.0 / Constants::kFixedDt);
        int red = 0, blue = 0;
        for (int i = 0; i < opts.matches; ++i) {
            const uint32_t seed = opts.seed + i;
            app.state_ = GameState{};
            auto& state = app.state_;
            state.map = map;
            if (!app.BeginHostSimulation(seed)) {
                throw std::runtime_error("Castle Charge needs a map with a working altar");
            }
            if (i == 0) {
                if (!opts.trace.empty()) {
                    trace.open(opts.trace);
                    if (!trace) throw std::runtime_error("Cannot write trace to " + opts.trace);
                }
                if (opts.results != "-") {
                    file.open(opts.results);
                    if (!file) throw std::runtime_error("Cannot write results to " + opts.results);
                }
                // Stream one match at a time so memory stays bounded in long tournaments.
                output << R"({"matches":[)";
            }
            int steps = 0;
            while (!state.match.match_finished && steps < opts.seconds * hz) {
                app.SimulateHostGameplay(static_cast<float>(Constants::kFixedDt));
                ++steps;
                // Discard render-only effects without advancing an audio or graphics device.
                state.particles.clear();
                state.composite_effects.clear();
                state.lightning_effects.clear();
                if (trace.is_open() && (steps * opts.trace_hz / hz != (steps - 1) * opts.trace_hz / hz ||
                                        state.match.match_finished)) {
                    Json sample = {{"seed", seed}, {"tick", steps}, {"players", Telemetry(state, app.bot_director_, true)}};
                    RecordTeams(sample, state);
                    trace << sample.dump() << '\n';
                }
            }
            const int winner = state.match.match_finished ? app.winning_team_ : -1;
            red += winner == Constants::kTeamRed;
            blue += winner == Constants::kTeamBlue;
            Json match = {{"seed", seed}, {"ticks", steps}, {"winner", Side(winner)},
                          {"players", Telemetry(state, app.bot_director_, false)}};
            std::string reason = opts.mode == "best" ? state.match.match_finished ? "kills" : "limit" : "timeout";
            RecordTeams(match, state);
            if (opts.mode == "castle" && std::any_of(state.castles.begin(), state.castles.end(),
                    [](const auto& castle) { return castle.level >= Constants::kCastleVictoryLevel; })) {
                reason = "level_5";
            }
            match["reason"] = reason;
            if (i != 0) output << ',';
            output << match.dump();
            if (!output || (trace.is_open() && !trace)) throw std::runtime_error("Cannot write simulation data");
        }
        const Json metadata = {{"map", opts.map}, {"mode", opts.mode}, {"seconds", opts.seconds}, {"seed", opts.seed},
                               {"red_loadout", opts.red_loadout.label}, {"blue_loadout", opts.blue_loadout.label},
                               {"difficulty", ai::SkillName(opts.skill)}, {"tick_rate", hz},
                               {"zone", app.state_.match.zone_enabled}, {"target_kills", opts.kills},
                               {"summary", {{"red", red}, {"blue", blue}, {"draw", opts.matches - red - blue}}}};
        output << ']';
        for (const auto& field : metadata.items()) output << ',' << Json(field.key()) << ':' << field.value();
        output << "}\n";
        if (file.is_open()) file.close();
        if (!output) throw std::runtime_error("Cannot finish results");
        if (trace.is_open()) {
            trace.close();
            if (!trace) throw std::runtime_error("Cannot finish trace");
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Headless simulation failed (" << e.what() << ")\n";
        return 1;
    }
}
