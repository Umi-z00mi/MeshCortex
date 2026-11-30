#pragma once

#include <cstddef>
#include <thread>

#include "meshcortex/message.hpp"
#include "meshcortex/message_queue.hpp"
#include "meshcortex/meshtastic_client.hpp"

namespace meshcortex
{

class ResponseSender
{
public:
    ResponseSender(MessageQueue<AIResponse> &responses,
                   MeshtasticClient &meshtastic,
                   std::size_t maxPacketSize,
                   std::uint32_t packetDelayMs);
    ~ResponseSender();

    ResponseSender(const ResponseSender &) = delete;
    ResponseSender &operator=(const ResponseSender &) = delete;

    void start();
    void stop();

private:
    void sendLoop();
    void sendResponse(const AIResponse &response);

    MessageQueue<AIResponse> &responses_;
    MeshtasticClient &meshtastic_;
    std::size_t maxPacketSize_;
    std::uint32_t packetDelayMs_;
    std::thread thread_;
};

}
