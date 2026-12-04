#pragma once

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <functional>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>

#include "meshtastic/mesh.pb.h"

namespace meshcortex
{

class MeshtasticClient
{
public:
    using ReceiveHandler =
        std::function<void(const meshtastic::MeshPacket &, std::uint32_t)>;
    using NodeInfoHandler =
        std::function<void(const meshtastic::NodeInfo &)>;

    MeshtasticClient(std::string host,
                     std::uint16_t port,
                     std::uint8_t channelIndex);
    ~MeshtasticClient();

    MeshtasticClient(const MeshtasticClient &) = delete;
    MeshtasticClient &operator=(const MeshtasticClient &) = delete;

    void connect();
    void run(const ReceiveHandler &handler,
             const volatile std::sig_atomic_t &stopRequested);
    void run(const ReceiveHandler &handler,
             const NodeInfoHandler &nodeInfoHandler,
             const volatile std::sig_atomic_t &stopRequested);
    void sendText(const std::string &text, std::uint32_t destination);
    void close();

private:
    bool readByte(unsigned char &value,
                  const volatile std::sig_atomic_t &stopRequested);
    bool readExact(char *buffer,
                   std::size_t length,
                   const volatile std::sig_atomic_t &stopRequested);
    bool readFrame(std::string &payload,
                   const volatile std::sig_atomic_t &stopRequested);
    std::string formatNodeNumber(std::uint32_t nodeNumber) const;
    std::uint32_t nextPacketId();
    void sendHeartbeatIfDue();
    void sendConfigRequest();
    void sendToRadio(const meshtastic::ToRadio &message);
    void writeFrame(const std::string &payload);

    std::string host_;
    std::uint16_t port_;
    std::uint8_t channelIndex_;
    std::mt19937 packetIdGenerator_;
    std::mutex packetIdMutex_;
    int socket_{-1};
    std::atomic<std::uint32_t> myNodeNumber_{0};
    std::atomic<bool> hasMyNodeNumber_{false};
    std::chrono::steady_clock::time_point lastHeartbeatTime_{};
    std::uint32_t nextHeartbeatNonce_{1};
    std::mutex writeMutex_;
    mutable std::mutex nodeNamesMutex_;
    std::unordered_map<std::uint32_t, std::string> nodeNames_;
};

}
