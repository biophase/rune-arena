#include "config/controls_manager.h"

#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>
#include "config/user_files.h"

#include "core/constants.h"

ControlsManager::ControlsManager(bool use_files)
    : controls_path_(use_files ? UserFiles::Path(Constants::kControlsFileName) : "") {}

bool ControlsManager::Load(ControlsBindings& current) const try {
    auto bindings = current;
    std::ifstream input(std::filesystem::u8path(controls_path_));
    if (!input.is_open()) {
        return false;
    }

    nlohmann::json json;
    input >> json;

    bindings.move_left = json.value("move_left", bindings.move_left);
    bindings.move_right = json.value("move_right", bindings.move_right);
    bindings.move_up = json.value("move_up", bindings.move_up);
    bindings.move_down = json.value("move_down", bindings.move_down);
    bindings.primary_action = json.value("primary_action", bindings.primary_action);
    bindings.grappling_hook_action = json.value("grappling_hook_action", bindings.grappling_hook_action);
    bindings.select_rune_slot_1 = json.value("select_rune_slot_1", bindings.select_rune_slot_1);
    bindings.select_rune_slot_2 = json.value("select_rune_slot_2", bindings.select_rune_slot_2);
    bindings.select_rune_slot_3 = json.value("select_rune_slot_3", bindings.select_rune_slot_3);
    bindings.select_rune_slot_4 = json.value("select_rune_slot_4", bindings.select_rune_slot_4);
    bindings.activate_item_slot_1 = json.value("activate_item_slot_1", bindings.activate_item_slot_1);
    bindings.activate_item_slot_2 = json.value("activate_item_slot_2", bindings.activate_item_slot_2);
    bindings.activate_item_slot_3 = json.value("activate_item_slot_3", bindings.activate_item_slot_3);
    bindings.activate_item_slot_4 = json.value("activate_item_slot_4", bindings.activate_item_slot_4);
    bindings.drop_main_weapon = json.value("drop_main_weapon", bindings.drop_main_weapon);
    bindings.toggle_inventory_mode = json.value("toggle_inventory_mode", bindings.toggle_inventory_mode);
    for (const auto& action : kActionRows) {
        const int binding = bindings.*(action.member);
        if ((binding < 0 && (binding < EncodeMouseBinding(MOUSE_BUTTON_BACK) || !IsMouseBinding(binding))) || binding >= 512) return false;
    }
    current = bindings;
    return true;
} catch (const nlohmann::json::exception&) {
    return false;
}

bool ControlsManager::Save(const ControlsBindings& bindings) const {
    nlohmann::json json;
    json["move_left"] = bindings.move_left;
    json["move_right"] = bindings.move_right;
    json["move_up"] = bindings.move_up;
    json["move_down"] = bindings.move_down;
    json["primary_action"] = bindings.primary_action;
    json["grappling_hook_action"] = bindings.grappling_hook_action;
    json["select_rune_slot_1"] = bindings.select_rune_slot_1;
    json["select_rune_slot_2"] = bindings.select_rune_slot_2;
    json["select_rune_slot_3"] = bindings.select_rune_slot_3;
    json["select_rune_slot_4"] = bindings.select_rune_slot_4;
    json["activate_item_slot_1"] = bindings.activate_item_slot_1;
    json["activate_item_slot_2"] = bindings.activate_item_slot_2;
    json["activate_item_slot_3"] = bindings.activate_item_slot_3;
    json["activate_item_slot_4"] = bindings.activate_item_slot_4;
    json["drop_main_weapon"] = bindings.drop_main_weapon;
    json["toggle_inventory_mode"] = bindings.toggle_inventory_mode;

    return UserFiles::Save(controls_path_, json.dump(2, ' ', false, nlohmann::json::error_handler_t::replace));
}

const std::string& ControlsManager::GetControlsPath() const { return controls_path_; }
