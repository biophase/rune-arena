#include "core/game_app.h"

#include <algorithm>
#include <filesystem>
#include <utility>

#include "core/constants.h"
#include "net/lan_discovery.h"
#include "net/preview_discovery.h"
#include "net/valve_transport.h"

void GameApp::MenuError(std::string message) {
    main_menu_status_message_ = std::move(message);
    main_menu_status_is_error_ = true;
}

void GameApp::BrowseRooms() {
    discovery_service_->Stop();
    main_menu_.page = MainMenuPage::Browser;
    main_menu_status_message_.clear();
    main_menu_status_is_error_ = false;
    if (main_menu_.mode == PlayMode::Preview) {
        const auto directory = std::filesystem::u8path(config_manager_.GetConfigPath()).parent_path() / "preview";
        discovery_service_ = std::make_unique<PreviewDiscovery>(directory);
    } else {
        discovery_service_ = std::make_unique<LanDiscovery>();
    }
    if (!discovery_service_->StartClientListener()) {
        MenuError(main_menu_.mode == PlayMode::Preview ? "Cannot open the local preview directory." :
                  "LAN discovery is unavailable. Try joining by IP.");
    }
}

void GameApp::HandleMainMenu(const MainMenuUiResult& action) {
    if (action.request_settings) {
        menu_logo_.Restart();
        rebinding_action_ = -1;
        dragging_volume_ = -1;
        game_menu_page_ = GameMenuPage::Settings;
    }
    if (action.request_exit_app) request_app_exit_ = true;
    if (action.request_back) {
        main_menu_status_message_.clear();
        main_menu_.edit_name = false;
        switch (main_menu_.page) {
            case MainMenuPage::Browser:
                discovery_service_->Stop();
                main_menu_.page = MainMenuPage::Play;
                break;
            case MainMenuPage::Join:
            case MainMenuPage::Create:
                main_menu_.page = MainMenuPage::Browser;
                break;
            case MainMenuPage::Play:
            case MainMenuPage::Root:
                main_menu_.page = MainMenuPage::Root;
                break;
        }
        return;
    }
    if (action.edited_address) main_menu_status_message_.clear();
    if (action.invalid_clipboard)
        return MenuError(main_menu_.mode == PlayMode::Preview ? "Copy a six-digit room code first." :
                                                               "Copy an IPv4 address with an optional port first.");
    if (action.request_browse) BrowseRooms();
    if (action.request_refresh) {
        main_menu_status_message_.clear();
        discovery_service_->Refresh();
    }
    if (action.request_host) StartAsHost();
    if (action.join) StartAsClient(*action.join);
    if (!action.request_direct) return;

    if (main_menu_.mode == PlayMode::Preview) {
        const auto host = discovery_service_->ResolveInvite(main_menu_.invite);
        if (!host) return MenuError("Room not found. Check the six-digit code.");
        StartAsClient(*host);
    } else if (auto endpoint = ParseLanAddress(main_menu_.address)) {
        DiscoveredHost host;
        host.endpoint = *endpoint;
        StartAsClient(host);
    } else {
        MenuError("Enter an address like 192.168.1.5 or 192.168.1.5:7967");
    }
}

int GameApp::MaxLobbyBots() const {
    if (main_menu_.mode == PlayMode::Local || headless_) return ai::kMaxBots;
    return std::max(0, Constants::kNetworkMaxPlayers - 1 - int(network_manager_.GetRemotePlayers().size()));
}

DiscoveredHost GameApp::RoomListing() const {
    DiscoveredHost room;
    room.endpoint = room_endpoint_;
    room.name = settings_.player_name;
    room.map = lobby_selected_map_label_;
    room.mode = lobby_mode_type_;
    room.access = main_menu_.access;
    room.humans = int(network_manager_.GetRemotePlayers().size()) + 1;
    room.capacity = Constants::kNetworkMaxPlayers;
    room.in_match = app_screen_ == AppScreen::InMatch || app_screen_ == AppScreen::PostMatch;
    // Auto-filled slots live only for this match. The editable lobby list
    // has already been restored when a guest leaves during play.
    room.bots = room.in_match ? int(std::count_if(state_.players.begin(), state_.players.end(),
                                                [](const Player& p) { return p.id >= ai::kBotIdBase; }))
                              : int(bot_slots_.size());
    room.valve_sockets = main_menu_.mode == PlayMode::Preview && ValveSocketsAvailable();
    return room;
}

void GameApp::StartAsHost() {
    if (player_name_buffer_[0]) {
        settings_.player_name = player_name_buffer_;
        config_manager_.Save(settings_);
    }
    const bool preview = main_menu_.mode == PlayMode::Preview;
    const bool local = main_menu_.mode == PlayMode::Local;
    using_valve_transport_ = preview && ValveSocketsAvailable();
    network_manager_.SetTransport(using_valve_transport_ ? MakeValveTransport() : nullptr);
    network_manager_.SetLocalPlayerName(settings_.player_name);
    room_endpoint_ = {};
    if (local) {
        network_manager_.StartLocal();
        room_label_ = "Local game";
    } else {
        room_endpoint_ = preview ?
            NetworkEndpoint::Loopback(0, std::uniform_int_distribution<int>(100000, 999999)(rng_)) :
            NetworkEndpoint::Lan({}, Constants::kDefaultPort);
        if (!network_manager_.StartHost(room_endpoint_)) {
            return MenuError(preview ? "Could not open a preview room." :
                                       "Could not host. Check that the LAN port is free.");
        }
        room_endpoint_.port = network_manager_.BoundPort();
    }

    discovery_service_->Stop();
    ClearRoundState();
    if (int(bot_slots_.size()) > MaxLobbyBots()) bot_slots_.resize(MaxLobbyBots());
    RefreshHostRoster();
    lobby_allow_cheats_ = false;
    RefreshLobbyMapCatalog();
    SetSelectedLobbyMapIndex(lobby_selected_map_index_);
    if (!local) {
        const bool listed = discovery_service_->StartHostBroadcaster(RoomListing());
        if (preview && !listed) {
            network_manager_.Stop();
            BrowseRooms();
            return MenuError("Could not register the room. Try hosting again.");
        }
        room_label_ = preview ? TextFormat("%s   /   %06d", RoomAccessName(main_menu_.access), int(room_endpoint_.lobby_id)) :
                                TextFormat("%s   %s:%d", listed ? "LAN" : "Direct IP only",
                                           discovery_service_->GetHostLocalIp().c_str(), room_endpoint_.port);
        main_menu_.page = MainMenuPage::Browser;
    }
    main_menu_status_message_.clear();
    main_menu_status_is_error_ = false;
    app_screen_ = AppScreen::Lobby;
}

void GameApp::StartAsClient(const DiscoveredHost& host) {
    if (!host.compatible) return MenuError("This room requires a different build or transport.");
    if (!host.CanJoin()) return MenuError(host.in_match ? "This match is underway." : "This room is full.");
    if (player_name_buffer_[0]) {
        settings_.player_name = player_name_buffer_;
        config_manager_.Save(settings_);
    }
    using_valve_transport_ = host.valve_sockets;
    network_manager_.SetTransport(using_valve_transport_ ? MakeValveTransport() : nullptr);
    network_manager_.SetLocalPlayerName(settings_.player_name);
    if (!network_manager_.StartClient() || !network_manager_.ConnectToHost(host.endpoint)) {
        network_manager_.Stop();
        return MenuError("Connection failed. Refresh the list and try again.");
    }
    discovery_service_->Stop();
    main_menu_status_message_.clear();
    main_menu_status_is_error_ = false;
    main_menu_.page = MainMenuPage::Browser;
    guest_auto_fill_ = false;
    room_endpoint_ = host.endpoint;
    room_label_ = host.endpoint.route == NetworkRoute::Lan ? host.Key() : "Preview   /   " + host.Key();
    lobby_players_.clear();
    applied_lobby_preview_map_key_.clear();
    ClearRoundState();
    connect_attempt_start_seconds_ = GetTime();
    app_screen_ = AppScreen::Connecting;
}

void GameApp::ReturnToLobby() {
    if (!network_manager_.IsConnected()) {
        ReturnToMainMenu();
        return MenuError("The host closed the room.");
    }
    ClearRoundState();
    app_screen_ = AppScreen::Lobby;
    if (network_manager_.IsHost()) {
        network_manager_.EnterLobby();
        RefreshHostRoster();
        PublishLobby();
    }
}
