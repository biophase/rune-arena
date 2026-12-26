#pragma once

#include <array>
#include <optional>
#include <string>

#include <raylib.h>

struct ControlsBindings {
    int move_left = KEY_A;
    int move_right = KEY_D;
    int move_up = KEY_W;
    int move_down = KEY_S;
    int primary_action = -1000;   // Mouse left encoded
    int grappling_hook_action = -1001;  // Mouse right encoded
    int select_rune_slot_1 = KEY_ONE;
    int select_rune_slot_2 = KEY_TWO;
    int select_rune_slot_3 = KEY_THREE;
    int select_rune_slot_4 = KEY_FOUR;
    int activate_item_slot_1 = KEY_FIVE;
    int activate_item_slot_2 = KEY_SIX;
    int activate_item_slot_3 = KEY_SEVEN;
    int activate_item_slot_4 = KEY_EIGHT;
    int toggle_inventory_mode = KEY_TAB;
    int drop_main_weapon = KEY_F1;
};

struct ActionRow {
    const char* label;
    int ControlsBindings::*member;
};

inline constexpr std::array<ActionRow, 16> kActionRows = {{
    {"Move Left", &ControlsBindings::move_left},
    {"Move Right", &ControlsBindings::move_right},
    {"Move Up", &ControlsBindings::move_up},
    {"Move Down", &ControlsBindings::move_down},
    {"Primary Action", &ControlsBindings::primary_action},
    {"Grappling Chain", &ControlsBindings::grappling_hook_action},
    {"Rune Slot 1", &ControlsBindings::select_rune_slot_1},
    {"Rune Slot 2", &ControlsBindings::select_rune_slot_2},
    {"Rune Slot 3", &ControlsBindings::select_rune_slot_3},
    {"Rune Slot 4", &ControlsBindings::select_rune_slot_4},
    {"Item Slot 1", &ControlsBindings::activate_item_slot_1},
    {"Item Slot 2", &ControlsBindings::activate_item_slot_2},
    {"Item Slot 3", &ControlsBindings::activate_item_slot_3},
    {"Item Slot 4", &ControlsBindings::activate_item_slot_4},
    {"Inventory Toggle", &ControlsBindings::toggle_inventory_mode},
    {"Drop Main Weapon", &ControlsBindings::drop_main_weapon},
}};

int EncodeMouseBinding(int mouse_button);
bool IsMouseBinding(int binding_code);
int DecodeMouseBinding(int binding_code);

bool IsBindingDown(int binding_code);
bool IsBindingPressed(int binding_code);
bool IsBindingReleased(int binding_code);
std::optional<int> PollAnyBindingPressed();
std::string BindingToString(int binding_code);
