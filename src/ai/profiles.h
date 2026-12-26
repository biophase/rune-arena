#pragma once

#include <string>
#include <vector>

#include "net/network_messages.h"

namespace ai {

constexpr int kMaxBots = 8;
constexpr int kBotIdBase = 100000;
constexpr int kAutoTeam = -1;

enum class Skill { Easy, Normal, Hard };
const char* SkillName(Skill skill);

struct Profile {
    std::string name = "balanced";
    float aggression = 0.55f;
    float objective = 0.78f;
    float control = 0.55f;
    float retreat = 0.30f;
    float prediction = 0.85f;
    float reserve = 0.25f;
    float loot = 0.58f;
    float dodge = 0.75f;
    float water = 0.38f;
    float combo = 0.70f;
    float arcane = 0.60f;
    float mastery = 0.65f;
    float health = 0.52f;
    float mana = 0.38f;
    float search = 0.65f;
    float contest = 0.55f;
    float channel = 0.60f;
};

struct BotSlot {
    int team = kAutoTeam;
    int profile = 0;
    Skill skill = Skill::Normal;
    // Headless balance trials can fix one castle tier for one player.
    std::string trial_loadout;
};

std::vector<Profile> LoadProfiles(const std::string& path);
int ProfileIndex(const std::vector<Profile>& profiles, const std::string& name);
void AppendBots(std::vector<LobbyPlayerInfo>& players, const std::vector<BotSlot>& bots,
                const std::vector<Profile>& profiles);

}  // namespace ai
