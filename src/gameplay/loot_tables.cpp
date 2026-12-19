#include "gameplay/loot_tables.h"

#include "assets/objects_database.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace {

using Json = nlohmann::json;

int Count(const Json& value) {
    if (!value.is_number_integer() || value < 0 || value > std::numeric_limits<int>::max()) {
        throw std::runtime_error("Expected a non-negative integer loot count");
    }
    return value.get<int>();
}

// Keep hundredths authored by the editor readable without rounding other data.
double SavedWeight(float weight) {
    const double decimal = std::round(100.0 * weight) / 100.0;
    return static_cast<float>(decimal) == weight ? decimal : weight;
}

LootTableLibrary::LootTable ReadTable(const std::string& id, const Json& value) {
    LootTableLibrary::LootTable table;
    table.id = id;
    if (value.contains("draw_counts")) {
        for (const auto& entry : value.at("draw_counts").get_ref<const Json::array_t&>()) {
            table.draw_counts.push_back({Count(entry.at("count")), entry.value("weight", 1.0f)});
        }
    }
    for (const auto& row : value.at("outcomes").get_ref<const Json::array_t&>()) {
        LootTableLibrary::LootOutcome outcome;
        outcome.weight = row.value("weight", 1.0f);
        for (const auto& item : row.at("items").get_ref<const Json::array_t&>()) {
            const int min = item.contains("min") ? Count(item.at("min")) : 1;
            const int max = item.contains("max") ? Count(item.at("max")) : min;
            if (min < 1 || max < min) throw std::runtime_error("Invalid item quantity range in " + id);
            outcome.items.push_back({item.at("object_id").get<std::string>(), min, max});
        }
        table.outcomes.push_back(std::move(outcome));
    }
    return table;
}

}  // namespace

bool LootTableLibrary::LoadFromFile(const std::string& path) {
    loaded_ = false;
    last_error_.clear();
    tables_.clear();
    source_bindings_.clear();
    match_supply_targets_per_player_.clear();

    std::ifstream file(path);
    if (!file.is_open()) {
        last_error_ = "failed to open loot tables";
        return false;
    }

    try {
        Json json;
        file >> json;
        if (json.contains("match_supply_targets")) {
            for (const auto& [id, value] : json.at("match_supply_targets").items()) {
                match_supply_targets_per_player_[id] = value.get<float>();
            }
        }
        for (const auto& [id, value] : json.at("tables").items()) {
            tables_.emplace(id, ReadTable(id, value));
        }
        for (const auto& [id, value] : json.at("bindings").items()) {
            source_bindings_[id] = value.get<std::string>();
        }
    } catch (const std::exception& ex) {
        last_error_ = std::string("Invalid loot tables: ") + ex.what();
        return false;
    }

    loaded_ = true;
    return true;
}

LootQuotaPlan LootTableLibrary::BuildMatchQuotaPlan(int player_count) const {
    LootQuotaPlan plan;
    for (const auto& [item_id, per_player] : match_supply_targets_per_player_) {
        const int total = static_cast<int>(std::ceil(std::max(0.0f, per_player) * static_cast<float>(std::max(0, player_count))));
        if (total > 0) {
            plan.guaranteed_counts[item_id] = total;
        }
    }
    return plan;
}

const LootTableLibrary::LootTable* LootTableLibrary::FindTableForSource(const std::string& source_object_id) const {
    const auto binding_it = source_bindings_.find(source_object_id);
    if (binding_it == source_bindings_.end()) {
        return nullptr;
    }
    const auto table_it = tables_.find(binding_it->second);
    return table_it == tables_.end() ? nullptr : &table_it->second;
}

int LootTableLibrary::SampleIntRange(int min_count, int max_count, std::mt19937& rng) {
    if (max_count <= min_count) {
        return std::max(1, min_count);
    }
    std::uniform_int_distribution<int> dist(min_count, max_count);
    return dist(rng);
}

int LootTableLibrary::SampleDrawCount(const LootTable& table, std::mt19937& rng) {
    if (table.draw_counts.empty()) {
        return 1;
    }
    float total_weight = 0.0f;
    for (const auto& entry : table.draw_counts) {
        total_weight += std::max(0.0f, entry.weight);
    }
    if (total_weight <= 0.0f) {
        return table.draw_counts.front().count;
    }
    std::uniform_real_distribution<float> dist(0.0f, total_weight);
    float cursor = dist(rng);
    for (const auto& entry : table.draw_counts) {
        if (entry.weight <= 0.0f) continue;
        cursor -= std::max(0.0f, entry.weight);
        if (cursor <= 0.0f) {
            return entry.count;
        }
    }
    return table.draw_counts.back().count;
}

const LootTableLibrary::LootOutcome* LootTableLibrary::SampleOutcome(const LootTable& table, std::mt19937& rng) {
    if (table.outcomes.empty()) {
        return nullptr;
    }
    float total_weight = 0.0f;
    for (const auto& outcome : table.outcomes) {
        total_weight += std::max(0.0f, outcome.weight);
    }
    if (total_weight <= 0.0f) {
        return &table.outcomes.front();
    }
    std::uniform_real_distribution<float> dist(0.0f, total_weight);
    float cursor = dist(rng);
    for (const auto& outcome : table.outcomes) {
        if (outcome.weight <= 0.0f) continue;
        cursor -= std::max(0.0f, outcome.weight);
        if (cursor <= 0.0f) {
            return &outcome;
        }
    }
    return &table.outcomes.back();
}

const LootTableLibrary::LootOutcome* LootTableLibrary::SelectQuotaOutcome(
    const LootTable& table, std::unordered_map<std::string, int>* quota_remaining) {
    if (quota_remaining == nullptr || quota_remaining->empty()) {
        return nullptr;
    }
    const LootOutcome* best_outcome = nullptr;
    int best_score = 0;
    for (const auto& outcome : table.outcomes) {
        int score = 0;
        for (const auto& item : outcome.items) {
            auto quota_it = quota_remaining->find(item.object_id);
            if (quota_it != quota_remaining->end() && quota_it->second > 0) {
                score += quota_it->second;
            }
        }
        if (score > best_score) {
            best_score = score;
            best_outcome = &outcome;
        }
    }
    return best_outcome;
}

std::vector<LootSpawn> LootTableLibrary::ResolveDrops(const std::string& source_object_id, const std::vector<DropEntry>& legacy_drops,
                                                      std::unordered_map<std::string, int>* quota_remaining,
                                                      std::mt19937& rng, const Overrides& overrides) const {
    std::vector<LootSpawn> spawns;
    const auto custom = overrides.find(source_object_id);
    const LootTable* table = custom == overrides.end() ? FindTableForSource(source_object_id) : &custom->second;
    if (table) {
        // Explicit map drops use their own weights from the first draw. They still count toward supply.
        const int draws = std::max(0, SampleDrawCount(*table, rng));
        for (int i = 0; i < draws; ++i) {
            const LootOutcome* outcome = custom == overrides.end() ? SelectQuotaOutcome(*table, quota_remaining) : nullptr;
            if (outcome == nullptr) {
                outcome = SampleOutcome(*table, rng);
            }
            if (outcome == nullptr) {
                continue;
            }
            for (const auto& item : outcome->items) {
                const int count = SampleIntRange(item.min_count, item.max_count, rng);
                spawns.push_back({item.object_id, count});
                if (quota_remaining) {
                    auto quota = quota_remaining->find(item.object_id);
                    if (quota != quota_remaining->end()) quota->second = std::max(0, quota->second - count);
                }
            }
        }
        return spawns;
    }

    for (const DropEntry& drop : legacy_drops) {
        bool force_drop = false;
        if (quota_remaining != nullptr) {
            auto quota_it = quota_remaining->find(drop.object_id);
            force_drop = quota_it != quota_remaining->end() && quota_it->second > 0;
        }
        std::uniform_real_distribution<float> chance_dist(0.0f, 1.0f);
        if (!force_drop && chance_dist(rng) > drop.chance) {
            continue;
        }
        const int count = SampleIntRange(std::max(1, drop.min_count), std::max(drop.min_count, drop.max_count), rng);
        spawns.push_back({drop.object_id, count});
        if (quota_remaining != nullptr) {
            auto quota_it = quota_remaining->find(drop.object_id);
            if (quota_it != quota_remaining->end()) {
                quota_it->second = std::max(0, quota_it->second - count);
            }
        }
    }
    return spawns;
}

std::string LootTableLibrary::ValidateOverride(const LootTable& table, const ObjectsDatabase& objects) {
    const auto valid_weight = [](float w) { return std::isfinite(w) && w >= 0 && w <= 10000; };
    bool any_draw = false;
    bool any_weight = false;
    for (const auto& entry : table.draw_counts) {
        if (entry.count < 0 || entry.count > 16 || !valid_weight(entry.weight)) return "Invalid draw count or weight";
        any_weight |= entry.weight > 0;
        any_draw |= entry.weight > 0 && entry.count > 0;
    }
    if (!any_weight) return "Give at least one draw count a positive weight";
    bool has_outcome = false;
    for (const auto& outcome : table.outcomes) {
        if (!valid_weight(outcome.weight) || outcome.items.empty() || outcome.items.size() > 16) {
            return "Each outcome needs a valid weight and 1 to 16 items";
        }
        has_outcome |= outcome.weight > 0;
        for (const auto& item : outcome.items) {
            const auto* proto = objects.FindById(item.object_id);
            if (!proto || proto->type != ObjectType::Consumable) return "Unknown drop item " + item.object_id;
            if (item.min_count < 1 || item.min_count > item.max_count || item.max_count > 16) {
                return "Item quantities must be between 1 and 16";
            }
        }
    }
    return any_draw && !has_outcome ? "Give at least one outcome a positive weight" : "";
}

bool LootTableLibrary::LoadOverrides(const std::string& path, const ObjectsDatabase& objects,
                                     Overrides& overrides, std::string& error) {
    try {
        std::ifstream input(path);
        nlohmann::json root;
        input >> root;
        const auto& entries = root.at("overrides");
        if (root.at("schema_version") != 1 || !entries.is_object()) {
            throw std::runtime_error("Unsupported map loot format");
        }
        Overrides parsed;
        for (const auto& [source, value] : entries.items()) {
            const auto* proto = objects.FindById(source);
            if (!proto || proto->type != ObjectType::Destructible || !proto->has_map_key) {
                throw std::runtime_error("Unknown destructible " + source);
            }
            auto table = ReadTable(source, value);
            const auto message = ValidateOverride(table, objects);
            if (!message.empty()) throw std::runtime_error(message);
            parsed.emplace(source, std::move(table));
        }
        overrides = std::move(parsed);
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

bool LootTableLibrary::SaveOverrides(const std::string& path, const Overrides& overrides) {
    Json root = {{"schema_version", 1}, {"overrides", Json::object()}};
    for (const auto& [source, table] : overrides) {
        Json draws = Json::array(), outcomes = Json::array();
        for (const auto& entry : table.draw_counts) {
            draws.push_back({{"count", entry.count}, {"weight", SavedWeight(entry.weight)}});
        }
        for (const auto& outcome : table.outcomes) {
            Json items = Json::array();
            for (const auto& item : outcome.items) {
                items.push_back({{"object_id", item.object_id}, {"min", item.min_count}, {"max", item.max_count}});
            }
            outcomes.push_back({{"weight", SavedWeight(outcome.weight)}, {"items", items}});
        }
        root["overrides"][source] = {{"draw_counts", draws}, {"outcomes", outcomes}};
    }
    std::ofstream output(path);
    output << root.dump(2) << '\n';
    output.close();
    return output.good();
}
