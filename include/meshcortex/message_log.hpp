#pragma once

#include <cstddef>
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
    // Does nothing until open() succeeds; failures are only logged.
    void add(bool outgoing,
             bool isChannel,
             const std::string &name,
             const std::string &text);
    std::vector<LogEntry> latest(std::size_t limit);

private:
    sqlite3 *database_{nullptr};
    std::map<NodeAddress, std::string> names_;
    std::mutex mutex_;
};

}
