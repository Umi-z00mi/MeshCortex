#include "meshcortex/message_queue.hpp"
#include "meshcortex/message_router.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include "meshtastic/portnums.pb.h"

namespace
{

void require(bool condition, const std::string &message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

meshtastic::MeshPacket textPacket(std::uint32_t from,
                                  std::uint32_t to,
                                  std::uint32_t channel,
                                  const std::string &text)
{
    meshtastic::MeshPacket packet;
    packet.set_from(from);
    packet.set_to(to);
    packet.set_channel(channel);
    packet.mutable_decoded()->set_portnum(meshtastic::TEXT_MESSAGE_APP);
    packet.mutable_decoded()->set_payload(text);
    return packet;
}

}

int main()
{
    try
    {
        constexpr std::uint32_t ownNode = 0x1234;
        constexpr std::uint32_t sender = 0x5678;
        constexpr std::uint32_t broadcast = 0xFFFFFFFF;
        meshcortex::MessageQueue<meshcortex::AIRequest> queue(4);
        meshcortex::MessageRouter router(queue, "!ai", 0, 32);

        router.handlePacket(textPacket(sender, broadcast, 0, "!ai hello"),
                            ownNode);
        meshcortex::AIRequest request{};
        require(queue.pop(request), "triggered channel request should be queued");
        require(request.destination == sender && request.prompt == "hello",
                "channel trigger should be stripped from the prompt");

        router.handlePacket(textPacket(sender, ownNode, 2, "private question"),
                            ownNode);
        require(queue.pop(request), "private message should be queued");
        require(request.destination == sender &&
                    request.prompt == "private question",
                "private message should preserve its prompt");

        router.handlePacket(textPacket(sender, broadcast, 0, "no trigger"),
                            ownNode);
        router.handlePacket(textPacket(sender, broadcast, 1, "!ai wrong channel"),
                            ownNode);
        router.handlePacket(textPacket(ownNode, broadcast, 0, "!ai self"),
                            ownNode);
        require(queue.size() == 0, "non-matching messages should be ignored");

        router.handlePacket(textPacket(sender, broadcast, 0,
                                       "!ai this prompt is much longer than the configured maximum"),
                            ownNode);
        require(queue.pop(request) && request.prompt.size() <= 32,
                "queued prompt should respect the configured byte limit");
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
