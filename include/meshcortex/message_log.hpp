#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <sqlite3.h>

#include "meshcortex/message.hpp"

namespace meshcortex
{

struct LogEntry
{
    std::string time; // local date and time
    bool outgoing{false};
    bool isChannel{false};
    std::string channel; // empty if unknown or direct
    std::string name;
    std::string text;
    std::optional<float> snr;
    std::optional<int> hops; // -1 for a direct route
    std::optional<double> latitude; // where it was collected
    std::optional<double> longitude;
};

struct Position
{
    double latitude{0};
    double longitude{0};
};

struct Node
{
    NodeAddress address{0};
    std::string name;
    int type{0};
    std::string lastAdvert; // local time, empty if unknown
    double latitude{0};
    double longitude{0};
};

// Persistent history of received messages and sent replies.
class MessageLog
{
public:
    MessageLog() = default;
    ~MessageLog();

    MessageLog(const MessageLog &) = delete;
    MessageLog &operator=(const MessageLog &) = delete;

    void open(const std::string &path);
    void setName(NodeAddress address, const std::string &name);
    std::string nameFor(NodeAddress address);
    // Stored name of a MeshCore or Meshtastic channel, or its number.
    std::string channelName(std::uint32_t index);
    // An empty channel means a direct message.
    // Does nothing until open() succeeds; failures are only logged.
    void add(bool outgoing,
             const std::string &channel,
             const std::string &name,
             const std::string &text,
             std::optional<float> snr = std::nullopt,
             std::optional<int> hops = std::nullopt);
    // Messages get this position while it is fresh.
    void setPosition(const Position &position);
    std::optional<Position> position();
    void saveNode(const Node &node, std::uint32_t lastAdvert);
    std::vector<Node> nodes();
    std::vector<LogEntry> latest(std::size_t limit);

private:
    sqlite3 *database_{nullptr};
    std::map<NodeAddress, std::string> names_;
    std::optional<Position> position_;
    std::chrono::steady_clock::time_point positionTime_{};
    std::mutex mutex_;

    std::optional<Position> freshPosition() const;
};

}
