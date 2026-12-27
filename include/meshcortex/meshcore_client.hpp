#pragma once

#include <chrono>
#include <csignal>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

#include "meshcortex/meshcore_protocol.hpp"
#include "meshcortex/message.hpp"

namespace meshcortex
{

class MeshCoreClient
{
public:
    using ReceiveHandler =
        std::function<void(const meshcore::TextMessage &)>;

    MeshCoreClient(std::string host,
                   std::uint16_t port,
                   std::uint8_t channelIndex);
    ~MeshCoreClient();

    MeshCoreClient(const MeshCoreClient &) = delete;
    MeshCoreClient &operator=(const MeshCoreClient &) = delete;

    void connect();
    void run(const ReceiveHandler &handler,
             const volatile std::sig_atomic_t &stopRequested);
    void sendText(const std::string &text, NodeAddress destination);
    void close();

private:
    bool readExact(char *buffer,
                   std::size_t length,
                   const volatile std::sig_atomic_t &stopRequested);
    bool readFrame(std::string &payload,
                   const volatile std::sig_atomic_t &stopRequested);
    void writeFrame(const std::string &payload);
    void requestNextMessage();
    bool isDuplicate(const meshcore::TextMessage &message);

    std::string host_;
    std::uint16_t port_;
    std::uint8_t channelIndex_;
    int socket_{-1};
    bool backlogDrained_{false};
    std::chrono::steady_clock::time_point lastPollTime_{};
    std::deque<std::string> recentMessages_;
    std::mutex writeMutex_;
};

}
