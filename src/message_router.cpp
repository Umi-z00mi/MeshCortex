#include "meshcortex/message_router.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

#include "meshtastic/portnums.pb.h"
#include "meshcortex/log.hpp"
#include "meshcortex/text_utils.hpp"

namespace meshcortex
{
namespace
{

std::string trim(const std::string &text)
{
    const auto first = std::find_if_not(text.begin(), text.end(),
                                        [](unsigned char ch)
                                        { return std::isspace(ch) != 0; });
    const auto last = std::find_if_not(text.rbegin(), text.rend(),
                                       [](unsigned char ch)
                                       { return std::isspace(ch) != 0; })
                          .base();
    if (first >= last)
    {
        return {};
    }
    return std::string(first, last);
}

}

MessageRouter::MessageRouter(MessageQueue<AIRequest> &requests,
                             std::string triggerWord,
                             std::uint8_t channelIndex,
                             std::size_t maxPromptLength)
    : requests_(requests),
      triggerWord_(std::move(triggerWord)),
      channelIndex_(channelIndex),
      maxPromptLength_(maxPromptLength)
{
}

void MessageRouter::handlePacket(const meshtastic::MeshPacket &packet,
                                 std::uint32_t myNodeNumber)
{
    if (!packet.has_decoded() ||
        packet.decoded().portnum() != meshtastic::TEXT_MESSAGE_APP)
    {
        return;
    }
    if (myNodeNumber == 0 || packet.from() == myNodeNumber)
    {
        return;
    }

    handleText(packet.from(), packet.decoded().payload(),
               packet.to() == myNodeNumber, packet.channel());
}

void MessageRouter::handleText(NodeAddress replyTo,
                               const std::string &text,
                               bool isPrivate,
                               std::uint32_t channel)
{
    if (text.empty())
    {
        return;
    }
    if (!isPrivate &&
        (channel != channelIndex_ ||
         text.compare(0, triggerWord_.size(), triggerWord_) != 0))
    {
        return;
    }

    auto prompt = isPrivate ? text : text.substr(triggerWord_.size());
    prompt = trim(prompt);
    if (prompt.empty())
    {
        return;
    }
    if (prompt.size() > maxPromptLength_)
    {
        prompt = truncateUtf8(prompt, maxPromptLength_);
    }
    if (prompt.empty())
    {
        return;
    }

    if (!requests_.push(AIRequest{replyTo, std::move(prompt)}))
    {
        logWarning("AI request queue is full or closed; incoming message dropped");
    }
}

}
