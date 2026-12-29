#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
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
             const std::string &text);
    std::vector<LogEntry> latest(std::size_t limit);

private:
    sqlite3 *database_{nullptr};
    std::map<NodeAddress, std::string> names_;
    std::mutex mutex_;
};

}
