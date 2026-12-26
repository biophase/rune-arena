#include "config/config_manager.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>
#include "config/user_files.h"

#include "core/constants.h"

ConfigManager::ConfigManager(bool use_files)
    : config_path_(use_files ? UserFiles::Path(Constants::kConfigFileName) : "") {}

bool ConfigManager::Load(UserSettings& current) const try {
    auto settings = current;
    std::ifstream input(std::filesystem::u8path(config_path_));
    if (!input.is_open()) {
        return false;
    }

    nlohmann::json json;
    input >> json;

    settings.player_name = json.value("player_name", settings.player_name);
    settings.window_width = json.value("window_width", settings.window_width);
    settings.window_height = json.value("window_height", settings.window_height);
    settings.fullscreen = json.value("fullscreen", settings.fullscreen);
    settings.show_network_debug_panel = json.value("show_network_debug_panel", settings.show_network_debug_panel);
    settings.master_volume = std::clamp(json.value("master_volume", settings.master_volume), 0.0f, 1.0f);
    settings.music_volume = std::clamp(json.value("music_volume", settings.music_volume), 0.0f, 1.0f);
    settings.sfx_volume = std::clamp(json.value("sfx_volume", settings.sfx_volume), 0.0f, 1.0f);
    settings.target_fps = std::clamp(json.value("target_fps", settings.target_fps), 30, 240);
    settings.show_fps = json.value("show_fps", settings.show_fps);
    settings.show_collision_shapes = json.value("show_collision_shapes", settings.show_collision_shapes);
    settings.show_trail_geometry = json.value("show_trail_geometry", settings.show_trail_geometry);
    settings.hide_own_influence_zones = json.value("hide_own_influence_zones", settings.hide_own_influence_zones);
    settings.enable_influence_zone_system =
        json.value("enable_influence_zone_system", settings.enable_influence_zone_system);
    settings.lobby_zone_enabled = json.value("lobby_zone_enabled", settings.lobby_zone_enabled);
    settings.lobby_shrink_tiles_per_second =
        json.value("lobby_shrink_tiles_per_second", settings.lobby_shrink_tiles_per_second);
    settings.lobby_min_arena_radius_tiles =
        json.value("lobby_min_arena_radius_tiles", settings.lobby_min_arena_radius_tiles);
    settings.lobby_mode_type = json.value("lobby_mode_type", settings.lobby_mode_type);
    settings.lobby_match_length_seconds =
        json.value("lobby_match_length_seconds", settings.lobby_match_length_seconds);
    settings.lobby_best_of_target_kills =
        json.value("lobby_best_of_target_kills", settings.lobby_best_of_target_kills);
    settings.lobby_shrink_start_seconds =
        json.value("lobby_shrink_start_seconds", settings.lobby_shrink_start_seconds);
    if (settings.player_name.empty() || settings.player_name.size() > 63 ||
        std::any_of(settings.player_name.begin(), settings.player_name.end(),
                    [](unsigned char ch) { return ch < 32; })) settings.player_name = "Player";
    settings.window_width = std::clamp(settings.window_width, 800, 8192);
    settings.window_height = std::clamp(settings.window_height, 540, 8192);
    current = settings;
    return true;
} catch (const nlohmann::json::exception&) {
    return false;
}

bool ConfigManager::Save(const UserSettings& settings) const {
    nlohmann::json json;
    json["player_name"] = settings.player_name;
    json["window_width"] = settings.window_width;
    json["window_height"] = settings.window_height;
    json["fullscreen"] = settings.fullscreen;
    json["show_network_debug_panel"] = settings.show_network_debug_panel;
    json["master_volume"] = settings.master_volume;
    json["music_volume"] = settings.music_volume;
    json["sfx_volume"] = settings.sfx_volume;
    json["target_fps"] = settings.target_fps;
    json["show_fps"] = settings.show_fps;
    json["show_collision_shapes"] = settings.show_collision_shapes;
    json["show_trail_geometry"] = settings.show_trail_geometry;
    json["hide_own_influence_zones"] = settings.hide_own_influence_zones;
    json["enable_influence_zone_system"] = settings.enable_influence_zone_system;
    json["lobby_zone_enabled"] = settings.lobby_zone_enabled;
    json["lobby_shrink_tiles_per_second"] = settings.lobby_shrink_tiles_per_second;
    json["lobby_min_arena_radius_tiles"] = settings.lobby_min_arena_radius_tiles;
    json["lobby_mode_type"] = settings.lobby_mode_type;
    json["lobby_match_length_seconds"] = settings.lobby_match_length_seconds;
    json["lobby_best_of_target_kills"] = settings.lobby_best_of_target_kills;
    json["lobby_shrink_start_seconds"] = settings.lobby_shrink_start_seconds;

    return UserFiles::Save(config_path_, json.dump(2, ' ', false, nlohmann::json::error_handler_t::replace));
}

const std::string& ConfigManager::GetConfigPath() const { return config_path_; }
