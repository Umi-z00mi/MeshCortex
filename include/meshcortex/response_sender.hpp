#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

#include "meshcortex/message.hpp"
#include "meshcortex/message_queue.hpp"

namespace meshcortex
{

class ResponseSender
{
public:
    using SendText =
        std::function<void(const std::string &, NodeAddress)>;

    ResponseSender(MessageQueue<AIResponse> &responses,
                   SendText sendText,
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
    SendText sendText_;
    std::size_t maxPacketSize_;
    std::uint32_t packetDelayMs_;
    std::thread thread_;
};

}
