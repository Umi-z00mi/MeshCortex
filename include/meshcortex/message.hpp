#pragma once

#include <cstdint>
#include <string>

namespace meshcortex
{

struct AIRequest
{
    std::uint32_t destination;
    std::string prompt;
};

struct AIResponse
{
    std::uint32_t destination;
    std::string text;
};

}
