#include "meshcortex/statistics_query.hpp"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <sstream>
#include <string>

namespace meshcortex
{
namespace
{

std::string lowerAscii(const std::string &text)
{
    std::string result = text;
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char ch)
                   { return static_cast<char>(std::tolower(ch)); });
    return result;
}

std::string trimText(std::string text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
    {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    text = text.substr(first, last - first + 1);
    while (!text.empty() &&
           (text.back() == '?' || text.back() == '!' ||
            text.back() == '.' || text.back() == ','))
    {
        text.pop_back();
    }
    return text;
}

bool contains(const std::string &text, const char *value)
{
    return text.find(value) != std::string::npos;
}

std::string nodeLabel(const ActiveNode &node)
{
    if (!node.name.empty())
    {
        return node.name;
    }

    std::ostringstream label;
    label << "0x" << std::hex << node.nodeId;
    return label.str();
}

bool requestsActiveNodeNames(const std::string &lower)
{
    const bool mentionsNodes =
        contains(lower, "node") || contains(lower, "узл") ||
        contains(lower, "възл");
    const bool asksAvailability =
        contains(lower, "available") || contains(lower, "online") ||
        contains(lower, "active") || contains(lower, "дост") ||
        contains(lower, "налич") || contains(lower, "актив");
    const bool asksForCount =
        contains(lower, "how many") || contains(lower, "count") ||
        contains(lower, "сколько") || contains(lower, "колко");
    return mentionsNodes && asksAvailability && !asksForCount;
}

bool parseChannel(const std::string &text, std::uint32_t &channel)
{
    const auto findChannel = text.find("channel");
    const auto findKanal = text.find("канал");
    std::size_t position = std::string::npos;
    if (findChannel != std::string::npos)
    {
        position = findChannel + 7;
    }
    if (findKanal != std::string::npos &&
        (position == std::string::npos || findKanal < position))
    {
        position = findKanal + 10;
    }
    if (position == std::string::npos)
    {
        return false;
    }

    while (position < text.size() &&
           (text[position] == ' ' || text[position] == ':'))
    {
        ++position;
    }
    if (position >= text.size() ||
        text[position] < '0' || text[position] > '9')
    {
        return false;
    }

    unsigned int parsed = 0;
    while (position < text.size() &&
           text[position] >= '0' && text[position] <= '9')
    {
        parsed = parsed * 10 + static_cast<unsigned int>(text[position] - '0');
        ++position;
    }
    if (parsed > 7)
    {
        return false;
    }
    channel = parsed;
    return true;
}

std::string extractPositionName(const std::string &text)
{
    const std::string lower = lowerAscii(text);
    const char *whereMarkers[] = {"where is ", "where's ", "position of ",
                                  "location of "};
    for (const auto *marker : whereMarkers)
    {
        const auto position = lower.find(marker);
        if (position != std::string::npos)
        {
            return trimText(text.substr(position + std::char_traits<char>::length(marker)));
        }
    }

    const char *bulgarianMarkers[] = {"къде е ", "позицията на ",
                                      "локацията на "};
    for (const auto *marker : bulgarianMarkers)
    {
        const auto position = text.find(marker);
        if (position != std::string::npos)
        {
            return trimText(text.substr(position +
                                        std::char_traits<char>::length(marker)));
        }
    }
    return {};
}

}

StatisticsQuery::StatisticsQuery(const NetworkStore &store)
    : store_(store)
{
}

std::optional<std::string> StatisticsQuery::buildDirectResponse(
    const std::string &prompt,
    std::int64_t now) const
{
    const std::string lower = lowerAscii(prompt);
    if (!requestsActiveNodeNames(lower))
    {
        return std::nullopt;
    }

    const auto nodes = store_.activeNodes(now - 24 * 60 * 60);
    if (nodes.empty())
    {
        return "През последните 24 часа MeshCortex не е получил съобщения от "
               "нито един възел.";
    }

    std::ostringstream response;
    response << "Възли, от които MeshCortex е получил съобщения през "
                "последните 24 часа: ";
    for (std::size_t index = 0; index < nodes.size(); ++index)
    {
        if (index != 0)
        {
            response << ", ";
        }
        response << nodeLabel(nodes[index]);
    }
    response << ".";
    return response.str();
}

std::optional<std::string> StatisticsQuery::buildFacts(
    const std::string &prompt,
    std::int64_t now) const
{
    const std::string lower = lowerAscii(prompt);

    const bool active24Explicit =
        contains(lower, "24") &&
        (contains(lower, "node") || contains(lower, "узл") ||
         contains(lower, "актив")) &&
        (contains(lower, "hour") || contains(lower, "час") ||
         contains(lower, "last") || contains(lower, "послед"));
    const bool activeAvailable =
        (contains(lower, "node") || contains(lower, "узл")) &&
         (contains(lower, "available") || contains(lower, "online") ||
           contains(lower, "active") || contains(lower, "достъп") ||
           contains(lower, "дост") || contains(lower, "налич") ||
           contains(lower, "актив"));
    const bool active24 = active24Explicit || activeAvailable;
    if (active24)
    {
        const auto count = store_.activeNodeCount(now - 24 * 60 * 60);
        std::ostringstream facts;
        facts << "Verified statistics facts:\n"
              << "- window: last 24 hours\n"
              << "- active_nodes: " << count << "\n"
              << "- source: local MeshCortex database\n"
              << "- instruction: answer with only this count; do not invent or "
                 "list node names\n"
              << "Question: " << prompt;
        return facts.str();
    }

    std::uint32_t channel = 0;
    const bool channelToday =
        parseChannel(lower, channel) &&
        (contains(lower, "message") || contains(lower, "съобщ") ||
         contains(lower, "today") || contains(lower, "днес"));
    if (channelToday)
    {
        std::int64_t since = now - (now % 86400);
        const auto count = store_.textMessageCount(channel, since);
        std::ostringstream facts;
        facts << "Verified statistics facts:\n"
              << "- window: today in UTC\n"
              << "- channel: " << channel << "\n"
              << "- message_count: " << count << "\n"
              << "- source: local MeshCortex database\n"
              << "Question: " << prompt;
        return facts.str();
    }

    const std::string positionName = extractPositionName(prompt);
    if (!positionName.empty())
    {
        std::uint32_t nodeId = 0;
        std::ostringstream facts;
        facts << "Verified statistics facts:\n";
        if (store_.resolveNodeName(positionName, nodeId))
        {
            const auto position = store_.latestPosition(nodeId);
            if (position.found)
            {
                facts << "- node: " << positionName << "\n"
                      << "- latitude: " << position.latitude << "\n"
                      << "- longitude: " << position.longitude << "\n"
                      << "- altitude_m: " << position.altitude << "\n"
                      << "- observed_at_unix: " << position.observedAt << "\n";
            }
            else
            {
                facts << "- node: " << positionName << "\n"
                      << "- position: not observed\n";
            }
        }
        else
        {
            facts << "- node: " << positionName << "\n"
                  << "- position: unknown node name\n";
        }
        facts << "- source: local MeshCortex database\n"
              << "Question: " << prompt;
        return facts.str();
    }

    return std::nullopt;
}

}
