#pragma once

#include <string>
#include <vector>

#include "net/discovery_service.h"

class MenuLogo;

struct MainMenuUiResult {
    bool request_host = false;
    bool request_join = false;
    bool request_exit_app = false;
    std::string selected_host_ip;
    int selected_host_port = 0;
    bool request_settings = false;
};

MainMenuUiResult DrawMainMenu(MenuLogo& logo, char* player_name_buffer, int player_name_buffer_size, char* join_ip_buffer,
                              int join_ip_buffer_size,
                              const std::vector<DiscoveredHost>& discovered_hosts,
                              const std::string& status_message, bool status_is_error);
