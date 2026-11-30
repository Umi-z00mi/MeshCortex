#pragma once

#include <cstddef>
#include <string>

namespace meshcortex
{

class OllamaClient
{
public:
    OllamaClient(std::string url,
                 std::string model,
                 std::string systemPrompt,
                 std::size_t maxResponseLength,
                 long timeoutSeconds);

    std::string generate(const std::string &prompt) const;

private:
    std::string url_;
    std::string model_;
    std::string systemPrompt_;
    std::size_t maxResponseLength_;
    long timeoutSeconds_;
};

}
