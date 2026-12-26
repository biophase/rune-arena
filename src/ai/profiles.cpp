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
        {"loot", &Profile::loot}, {"dodge", &Profile::dodge}, {"water", &Profile::water}, {"combo", &Profile::combo},
        {"arcane", &Profile::arcane}, {"mastery", &Profile::mastery}, {"health", &Profile::health},
        {"mana", &Profile::mana}, {"search", &Profile::search}, {"contest", &Profile::contest},
        {"channel", &Profile::channel}
    };
    std::vector<Profile> result;
    for (auto it = json.begin(); it != json.end(); ++it) {
        Profile profile;
        profile.name = it.key();
        if (profile.name.empty() || profile.name.size() > 18 ||
            profile.name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos) {
            throw std::runtime_error("Invalid bot name " + profile.name);
        }
        // The original ten fields remain mandatory. Older catalogs inherit
        // the defaults for new decisions. Reject typos even in optional fields.
        if (!it->is_object() || it->size() < 10) {
            throw std::runtime_error("Expected the original ten traits for " + profile.name);
        }
        size_t recognized = 0;
        for (const auto& [key, member] : fields) {
            if (recognized >= 10 && !it->contains(key)) continue;
            const float value = it->at(key).get<float>();
            if (!std::isfinite(value) || value < 0 || value > 1) {
                throw std::runtime_error(profile.name + "." + key + " must be between 0 and 1");
            }
            profile.*member = value;
            ++recognized;
        }
        if (recognized != it->size()) throw std::runtime_error("Unknown trait for " + profile.name);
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
