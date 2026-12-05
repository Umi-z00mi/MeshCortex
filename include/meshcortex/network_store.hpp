#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;

namespace meshcortex
{

struct PositionObservation
{
    std::uint32_t nodeId;
    double latitude;
    double longitude;
    double altitude;
    std::int64_t observedAt;
};

struct LatestPosition
{
    bool found{false};
    double latitude{0};
    double longitude{0};
    double altitude{0};
    std::int64_t observedAt{0};
};

struct ActiveNode
{
    std::uint32_t nodeId{0};
    std::string name;
};

class NetworkStore
{
public:
    explicit NetworkStore(std::string databasePath);
    ~NetworkStore();

    NetworkStore(const NetworkStore &) = delete;
    NetworkStore &operator=(const NetworkStore &) = delete;

    void open();
    void close();
    void cleanup(std::int64_t olderThan);

    void upsertNode(std::uint32_t nodeId,
                    const std::string &longName,
                    const std::string &shortName,
                    std::int64_t observedAt);
    void recordPacket(std::uint32_t packetId,
                      std::uint32_t fromNodeId,
                      std::uint32_t toNodeId,
                      std::uint32_t channel,
                      int rssi,
                      float snr,
                      std::uint32_t hopLimit,
                      std::int64_t observedAt);
    void recordTextMessage(std::uint32_t fromNodeId,
                           std::uint32_t channel,
                           std::size_t byteLength,
                           std::uint32_t portnum,
                           std::int64_t observedAt);
    void recordPosition(const PositionObservation &observation);
    void recordTelemetry(std::uint32_t nodeId,
                         const std::string &telemetryType,
                         double value,
                         const std::string &unit,
                         std::int64_t observedAt);

    std::uint64_t activeNodeCount(std::int64_t since) const;
    std::vector<ActiveNode> activeNodes(std::int64_t since) const;
    std::uint64_t textMessageCount(std::uint32_t channel,
                                   std::int64_t since) const;
    LatestPosition latestPosition(std::uint32_t nodeId) const;
    bool resolveNodeName(const std::string &name,
                         std::uint32_t &nodeId) const;

private:
    void execute(const std::string &sql);
    void configureSchema();

    std::string databasePath_;
    sqlite3 *database_{nullptr};
    mutable std::mutex mutex_;
};

}
