#pragma once

#include <memory>

#include "net/network_transport.h"

// Standalone GameNetworkingSockets is a loopback-only integration test.
// The Steamworks backend must supply authenticated lobby membership and SDR.
bool ValveSocketsAvailable();
std::unique_ptr<INetworkTransport> MakeValveTransport();
