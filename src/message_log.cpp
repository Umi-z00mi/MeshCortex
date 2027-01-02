#include "meshcortex/message_log.hpp"

#include <cstdio>
#include <stdexcept>

#include "meshcortex/log.hpp"

namespace meshcortex
{
namespace
{

std::string column(sqlite3_stmt *statement, int index)
{
    const auto *value = sqlite3_column_text(statement, index);
    return value == nullptr ? std::string()
                            : reinterpret_cast<const char *>(value);
}

}

MessageLog::~MessageLog()
{
    sqlite3_close(database_);
}

void MessageLog::open(const std::string &path)
{
    std::lock_guard<std::mutex> lock(mutex_);
    constexpr const char *schema =
        "CREATE TABLE IF NOT EXISTS messages ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "created_at INTEGER NOT NULL DEFAULT (strftime('%s','now')),"
        "outgoing INTEGER NOT NULL,"
        "is_channel INTEGER NOT NULL,"
        "name TEXT NOT NULL,"
        "text TEXT NOT NULL)";
    if (sqlite3_open(path.c_str(), &database_) != SQLITE_OK ||
        sqlite3_exec(database_, schema, nullptr, nullptr, nullptr) !=
            SQLITE_OK)
    {
        const std::string error = sqlite3_errmsg(database_);
        sqlite3_close(database_);
        database_ = nullptr;
        throw std::runtime_error("cannot open message log '" + path +
                                 "': " + error);
    }
    sqlite3_busy_timeout(database_, 2000);
    // Databases from 0.9.0 lack this column; the error if it exists is expected.
    sqlite3_exec(database_,
                 "ALTER TABLE messages ADD COLUMN channel TEXT NOT NULL "
                 "DEFAULT ''",
                 nullptr, nullptr, nullptr);
    // Columns and the table added in 0.11.0.
    sqlite3_exec(database_, "ALTER TABLE messages ADD COLUMN snr REAL",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(database_, "ALTER TABLE messages ADD COLUMN hops INTEGER",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(database_,
                 "CREATE TABLE IF NOT EXISTS nodes ("
                 "address INTEGER PRIMARY KEY, name TEXT NOT NULL,"
                 "type INTEGER NOT NULL, last_advert INTEGER NOT NULL,"
                 "latitude REAL NOT NULL, longitude REAL NOT NULL)",
                 nullptr, nullptr, nullptr);
    // Columns added in 0.12.0.
    sqlite3_exec(database_, "ALTER TABLE messages ADD COLUMN latitude REAL",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(database_, "ALTER TABLE messages ADD COLUMN longitude REAL",
                 nullptr, nullptr, nullptr);
    // Rename the fallback channel names stored by versions before 0.10.1.
    sqlite3_exec(database_,
                 "UPDATE messages SET channel = 'Channel ' || substr(channel, 7) "
                 "WHERE channel GLOB 'Канал [0-7]'",
                 nullptr, nullptr, nullptr);
}

void MessageLog::setName(NodeAddress address, const std::string &name)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!name.empty())
    {
        names_[address] = name;
    }
}

std::string MessageLog::nameFor(NodeAddress address)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = names_.find(address);
    if (found != names_.end())
    {
        return found->second;
    }
    char id[24];
    std::snprintf(id, sizeof(id), "%llx",
                  static_cast<unsigned long long>(address));
    return id;
}

std::string MessageLog::channelName(std::uint32_t index)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = names_.find(channelAddress | index);
    return found != names_.end() ? found->second
                                 : "Channel " + std::to_string(index);
}

void MessageLog::setPosition(const Position &position)
{
    std::lock_guard<std::mutex> lock(mutex_);
    position_ = position;
    positionTime_ = std::chrono::steady_clock::now();
}

std::optional<Position> MessageLog::position()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return freshPosition();
}

// The caller holds the mutex. Older positions may no longer be true.
std::optional<Position> MessageLog::freshPosition() const
{
    if (std::chrono::steady_clock::now() - positionTime_ >
        std::chrono::minutes(2))
    {
        return std::nullopt;
    }
    return position_;
}

void MessageLog::add(bool outgoing,
                     const std::string &channel,
                     const std::string &name,
                     const std::string &text,
                     std::optional<float> snr,
                     std::optional<int> hops)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (database_ == nullptr)
    {
        return;
    }
    sqlite3_stmt *statement = nullptr;
    bool stored = sqlite3_prepare_v2(
                      database_,
                      "INSERT INTO messages "
                      "(outgoing, is_channel, name, text, channel, snr, hops, "
                      "latitude, longitude) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                      -1, &statement, nullptr) == SQLITE_OK;
    if (stored)
    {
        sqlite3_bind_int(statement, 1, outgoing ? 1 : 0);
        sqlite3_bind_int(statement, 2, channel.empty() ? 0 : 1);
        sqlite3_bind_text(statement, 3, name.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(statement, 4, text.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(statement, 5, channel.c_str(), -1, SQLITE_TRANSIENT);
        // Unbound parameters stay NULL.
        if (snr)
        {
            sqlite3_bind_double(statement, 6, *snr);
        }
        if (hops)
        {
            sqlite3_bind_int(statement, 7, *hops);
        }
        if (const auto here = freshPosition())
        {
            sqlite3_bind_double(statement, 8, here->latitude);
            sqlite3_bind_double(statement, 9, here->longitude);
        }
        stored = sqlite3_step(statement) == SQLITE_DONE;
    }
    if (!stored)
    {
        logWarning(std::string("Cannot store message: ") +
                   sqlite3_errmsg(database_));
    }
    sqlite3_finalize(statement);
}

std::vector<LogEntry> MessageLog::latest(std::size_t limit)
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<LogEntry> entries;
    if (database_ == nullptr)
    {
        return entries;
    }
    sqlite3_stmt *statement = nullptr;
    if (sqlite3_prepare_v2(
            database_,
            "SELECT datetime(created_at, 'unixepoch', 'localtime'), "
            "outgoing, is_channel, name, text, channel, snr, hops, "
            "latitude, longitude FROM messages "
            "ORDER BY id DESC LIMIT ?",
            -1, &statement, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int64(statement, 1, static_cast<sqlite3_int64>(limit));
        while (sqlite3_step(statement) == SQLITE_ROW)
        {
            entries.push_back({column(statement, 0),
                               sqlite3_column_int(statement, 1) != 0,
                               sqlite3_column_int(statement, 2) != 0,
                               column(statement, 5),
                               column(statement, 3),
                               column(statement, 4),
                               std::nullopt,
                               std::nullopt,
                               std::nullopt,
                               std::nullopt});
            if (sqlite3_column_type(statement, 8) != SQLITE_NULL &&
                sqlite3_column_type(statement, 9) != SQLITE_NULL)
            {
                entries.back().latitude = sqlite3_column_double(statement, 8);
                entries.back().longitude = sqlite3_column_double(statement, 9);
            }
            if (sqlite3_column_type(statement, 6) != SQLITE_NULL)
            {
                entries.back().snr = static_cast<float>(
                    sqlite3_column_double(statement, 6));
            }
            if (sqlite3_column_type(statement, 7) != SQLITE_NULL)
            {
                entries.back().hops = sqlite3_column_int(statement, 7);
            }
        }
    }
    sqlite3_finalize(statement);
    return entries;
}

void MessageLog::saveNode(const Node &node, std::uint32_t lastAdvert)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (database_ == nullptr)
    {
        return;
    }
    sqlite3_stmt *statement = nullptr;
    if (sqlite3_prepare_v2(database_,
                           "INSERT OR REPLACE INTO nodes VALUES "
                           "(?, ?, ?, ?, ?, ?)",
                           -1, &statement, nullptr) == SQLITE_OK)
    {
        sqlite3_bind_int64(statement, 1,
                           static_cast<sqlite3_int64>(node.address));
        sqlite3_bind_text(statement, 2, node.name.c_str(), -1,
                          SQLITE_TRANSIENT);
        sqlite3_bind_int(statement, 3, node.type);
        sqlite3_bind_int64(statement, 4, lastAdvert);
        sqlite3_bind_double(statement, 5, node.latitude);
        sqlite3_bind_double(statement, 6, node.longitude);
        if (sqlite3_step(statement) != SQLITE_DONE)
        {
            logWarning(std::string("Cannot store node: ") +
                       sqlite3_errmsg(database_));
        }
    }
    sqlite3_finalize(statement);
}

std::vector<Node> MessageLog::nodes()
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Node> result;
    if (database_ == nullptr)
    {
        return result;
    }
    sqlite3_stmt *statement = nullptr;
    if (sqlite3_prepare_v2(
            database_,
            "SELECT address, name, type, CASE last_advert WHEN 0 THEN '' "
            "ELSE datetime(last_advert, 'unixepoch', 'localtime') END, "
            "latitude, longitude FROM nodes ORDER BY last_advert DESC",
            -1, &statement, nullptr) == SQLITE_OK)
    {
        while (sqlite3_step(statement) == SQLITE_ROW)
        {
            result.push_back(
                {static_cast<NodeAddress>(sqlite3_column_int64(statement, 0)),
                 column(statement, 1),
                 sqlite3_column_int(statement, 2),
                 column(statement, 3),
                 sqlite3_column_double(statement, 4),
                 sqlite3_column_double(statement, 5)});
        }
    }
    sqlite3_finalize(statement);
    return result;
}

}
