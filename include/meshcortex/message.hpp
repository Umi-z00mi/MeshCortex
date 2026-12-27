#pragma once

#include <cstdint>
#include <string>

namespace meshcortex
{

// Meshtastic node number or MeshCore 6-byte public key prefix.
using NodeAddress = std::uint64_t;

// Marks a reply that goes to the configured MeshCore channel.
constexpr NodeAddress channelAddress = 1ULL << 63;

struct AIRequest
{
    NodeAddress destination;
    std::string prompt;
};

struct AIResponse
{
    NodeAddress destination;
    std::string text;
};

}
