#pragma once

#include <optional>
#include <string>
#include <vector>

#include "net/discovery_service.h"

class MenuLogo;

enum class MainMenuPage { Root, Play, Browser, Create, Join };

struct MainMenuState {
    MainMenuPage page = MainMenuPage::Root;
    PlayMode mode = PlayMode::Local;
    RoomAccess access = RoomAccess::Public;
    bool edit_name = false;
    bool friends_only = false;
    bool open_only = false;
    int mode_filter = -1;
    int scroll = 0;
    std::string selection;
    char address[64] = "127.0.0.1";
    char invite[7] = {};
};

struct MainMenuUiResult {
    bool request_host = false;
    bool request_browse = false;
    bool request_refresh = false;
    bool request_back = false;
    bool invalid_clipboard = false;
    bool edited_address = false;
    bool request_direct = false;
    bool request_exit_app = false;
    bool request_settings = false;
    std::optional<DiscoveredHost> join;
};

MainMenuUiResult DrawMainMenu(MenuLogo& logo, MainMenuState& menu, char* name, int name_size,
                              const std::vector<DiscoveredHost>& rooms, const std::string& status, bool error);
bool DrawConnecting(const std::string& status, double elapsed);
