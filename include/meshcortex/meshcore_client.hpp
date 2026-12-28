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
    // isBacklog marks messages queued before MeshCortex connected.
    using ReceiveHandler =
        std::function<void(const meshcore::TextMessage &, bool isBacklog)>;
    using ContactHandler =
        std::function<void(NodeAddress, const std::string &name)>;

    MeshCoreClient(std::string host,
                   std::uint16_t port,
                   std::uint8_t channelIndex);
    ~MeshCoreClient();

    MeshCoreClient(const MeshCoreClient &) = delete;
    MeshCoreClient &operator=(const MeshCoreClient &) = delete;

    void connect();
    void run(const ReceiveHandler &handler,
             const ContactHandler &contactHandler,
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
    void requestContacts();
    bool isDuplicate(const meshcore::TextMessage &message);

    std::string host_;
    std::uint16_t port_;
    std::uint8_t channelIndex_;
    int socket_{-1};
    bool backlogDrained_{false};
    std::chrono::steady_clock::time_point lastPollTime_{};
    std::chrono::steady_clock::time_point lastContactsTime_{};
    std::deque<std::string> recentMessages_;
    std::mutex writeMutex_;
};

}
