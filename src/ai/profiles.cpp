#include "ai/profiles.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace ai {

const char* SkillName(Skill skill) {
    switch (skill) {
        case Skill::Easy: return "Easy";
        case Skill::Hard: return "Hard";
        default: return "Normal";
    }
}

std::vector<Profile> LoadProfiles(const std::string& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot open bot profiles at " + path);
    const auto json = nlohmann::ordered_json::parse(input);
    if (!json.is_object() || json.empty()) throw std::runtime_error("Expected a nonempty object of bot profiles");
    const std::pair<const char*, float Profile::*> fields[] = {
        {"aggression", &Profile::aggression}, {"objective", &Profile::objective}, {"control", &Profile::control},
        {"retreat", &Profile::retreat}, {"prediction", &Profile::prediction}, {"reserve", &Profile::reserve},
        {"loot", &Profile::loot}, {"dodge", &Profile::dodge}, {"water", &Profile::water}, {"combo", &Profile::combo}
    };
    std::vector<Profile> result;
    for (auto it = json.begin(); it != json.end(); ++it) {
        Profile profile;
        profile.name = it.key();
        if (profile.name.empty() || profile.name.size() > 18 ||
            profile.name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos) {
            throw std::runtime_error("Invalid bot name " + profile.name);
        }
        if (!it->is_object() || it->size() != std::size(fields)) {
            throw std::runtime_error("Expected ten traits for " + profile.name);
        }
        for (const auto& [key, member] : fields) {
            const float value = it->at(key).get<float>();
            if (!std::isfinite(value) || value < 0 || value > 1) {
                throw std::runtime_error(profile.name + "." + key + " must be between 0 and 1");
            }
            profile.*member = value;
        }
        result.push_back(profile);
    }
    return result;
}

int ProfileIndex(const std::vector<Profile>& profiles, const std::string& name) {
    for (size_t i = 0; i < profiles.size(); ++i) {
        if (profiles[i].name == name) return static_cast<int>(i);
    }
    throw std::runtime_error("Unknown bot profile " + name);
}

void AppendBots(std::vector<LobbyPlayerInfo>& players, const std::vector<BotSlot>& bots,
                const std::vector<Profile>& profiles) {
    int balance = 0;
    for (const auto& player : players) balance += player.team == Constants::kTeamRed ? 1 : -1;
    for (const auto& bot : bots) {
        if (bot.team != kAutoTeam) balance += bot.team == Constants::kTeamRed ? 1 : -1;
    }
    for (size_t i = 0; i < bots.size(); ++i) {
        const auto& bot = bots[i];
        int team = bot.team;
        if (team == kAutoTeam) {
            team = balance > 0 ? Constants::kTeamBlue : Constants::kTeamRed;
            balance += team == Constants::kTeamRed ? 1 : -1;
        }
        const auto& profile = profiles.at(bot.profile);
        players.push_back({kBotIdBase + static_cast<int>(i), "AI " + std::to_string(i + 1) + " " + profile.name, team});
    }
}

}  // namespace ai
