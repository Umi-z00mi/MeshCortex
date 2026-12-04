#pragma once

#include <cstdint>
#include <string>
#include <thread>

#include "meshcortex/message_queue.hpp"
#include "meshcortex/network_store.hpp"

#include "meshtastic/mesh.pb.h"

namespace meshcortex
{

struct StatisticsEvent
{
    enum class Kind
    {
        Node,
        Packet,
        TextMessage,
        Position,
        Telemetry
    };

    Kind kind;
    std::uint32_t nodeId{0};
    std::uint32_t otherNodeId{0};
    std::uint32_t channel{0};
    std::uint32_t packetId{0};
    std::uint32_t portnum{0};
    std::uint32_t hopLimit{0};
    std::size_t byteLength{0};
    int rssi{0};
    float snr{0};
    double latitude{0};
    double longitude{0};
    double altitude{0};
    double value{0};
    std::int64_t observedAt{0};
    std::string name;
    std::string shortName;
    std::string telemetryType;
    std::string unit;
};

class StatisticsCollector
{
public:
    StatisticsCollector(NetworkStore &store, std::size_t queueCapacity);
    ~StatisticsCollector();

    void start();
    void stop();
    void recordNode(const meshtastic::NodeInfo &nodeInfo);
    void recordPacket(const meshtastic::MeshPacket &packet);

private:
    void writerLoop();

    NetworkStore &store_;
    MessageQueue<StatisticsEvent> events_;
    std::thread writerThread_;
};

}
