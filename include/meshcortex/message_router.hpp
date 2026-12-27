#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "meshtastic/mesh.pb.h"
#include "meshcortex/message.hpp"
#include "meshcortex/message_queue.hpp"

namespace meshcortex
{

class MessageRouter
{
public:
    MessageRouter(MessageQueue<AIRequest> &requests,
                  std::string triggerWord,
                  std::uint8_t channelIndex,
                  std::size_t maxPromptLength);

    void handlePacket(const meshtastic::MeshPacket &packet,
                      std::uint32_t myNodeNumber);
    void handleText(NodeAddress replyTo,
                    const std::string &text,
                    bool isPrivate,
                    std::uint32_t channel);

private:
    MessageQueue<AIRequest> &requests_;
    std::string triggerWord_;
    std::uint8_t channelIndex_;
    std::size_t maxPromptLength_;
};

}
