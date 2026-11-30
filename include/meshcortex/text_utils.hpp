#pragma once

#include <algorithm>
#include <string>
#include <vector>

namespace meshcortex
{

inline std::size_t utf8PrefixLength(const std::string &text,
                                    std::size_t maxBytes)
{
    std::size_t length = std::min(text.size(), maxBytes);
    if (length == text.size())
    {
        return length;
    }

    while (length > 0 &&
           (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80)
    {
        --length;
    }
    return length;
}

inline std::string truncateUtf8(const std::string &text, std::size_t maxBytes)
{
    return text.substr(0, utf8PrefixLength(text, maxBytes));
}

inline std::vector<std::string> splitUtf8(const std::string &text,
                                          std::size_t maxBytes)
{
    std::vector<std::string> chunks;
    if (text.empty())
    {
        return chunks;
    }

    std::size_t offset = 0;
    while (offset < text.size())
    {
        const std::size_t length =
            utf8PrefixLength(text.substr(offset), maxBytes);
        if (length == 0)
        {
            return {};
        }
        chunks.push_back(text.substr(offset, length));
        offset += length;
    }
    return chunks;
}

}
