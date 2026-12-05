#include "meshcortex/network_store.hpp"

#include <sqlite3.h>

#include <cstdio>
#include <stdexcept>
#include <utility>

namespace meshcortex
{
namespace
{

std::string sqliteError(sqlite3 *database)
{
    return database != nullptr && sqlite3_errmsg(database) != nullptr
               ? sqlite3_errmsg(database)
               : "SQLite database is unavailable";
}

}

NetworkStore::NetworkStore(std::string databasePath)
    : databasePath_(std::move(databasePath))
{
}

NetworkStore::~NetworkStore()
{
    close();
}

void NetworkStore::execute(const std::string &sql)
{
    char *errorMessage = nullptr;
    const int result =
        sqlite3_exec(database_, sql.c_str(), nullptr, nullptr, &errorMessage);
    if (result != SQLITE_OK)
    {
        const std::string detail =
            errorMessage != nullptr ? errorMessage : sqliteError(database_);
        sqlite3_free(errorMessage);
        throw std::runtime_error("SQLite error: " + detail);
    }
}

void NetworkStore::configureSchema()
{
    execute(
        "PRAGMA journal_mode=WAL;"
        "PRAGMA synchronous=NORMAL;"
        "PRAGMA foreign_keys=ON;"
        "PRAGMA busy_timeout=5000;"
        "CREATE TABLE IF NOT EXISTS nodes("
        "node_id INTEGER PRIMARY KEY,"
        "long_name TEXT,"
        "short_name TEXT,"
        "first_seen_unix INTEGER NOT NULL,"
        "last_seen_unix INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS packet_events("
        "id INTEGER PRIMARY KEY,"
        "packet_id INTEGER NOT NULL,"
        "from_node_id INTEGER NOT NULL,"
        "to_node_id INTEGER NOT NULL,"
        "channel INTEGER NOT NULL,"
        "rssi INTEGER,"
        "snr REAL,"
        "hop_limit INTEGER,"
        "observed_at INTEGER NOT NULL);"
        "CREATE INDEX IF NOT EXISTS idx_packet_events_observed "
        "ON packet_events(observed_at);"
        "CREATE TABLE IF NOT EXISTS text_messages("
        "id INTEGER PRIMARY KEY,"
        "from_node_id INTEGER NOT NULL,"
        "channel INTEGER NOT NULL,"
        "byte_length INTEGER NOT NULL,"
        "portnum INTEGER NOT NULL,"
        "observed_at INTEGER NOT NULL);"
        "CREATE INDEX IF NOT EXISTS idx_text_messages_observed "
        "ON text_messages(observed_at, channel);"
        "CREATE TABLE IF NOT EXISTS position_events("
        "id INTEGER PRIMARY KEY,"
        "node_id INTEGER NOT NULL,"
        "latitude REAL NOT NULL,"
        "longitude REAL NOT NULL,"
        "altitude REAL NOT NULL,"
        "observed_at INTEGER NOT NULL);"
        "CREATE INDEX IF NOT EXISTS idx_position_events_node "
        "ON position_events(node_id, observed_at);"
        "CREATE TABLE IF NOT EXISTS telemetry("
        "id INTEGER PRIMARY KEY,"
        "node_id INTEGER NOT NULL,"
        "telemetry_type TEXT NOT NULL,"
        "value REAL NOT NULL,"
        "unit TEXT NOT NULL,"
        "observed_at INTEGER NOT NULL);"
        "CREATE INDEX IF NOT EXISTS idx_telemetry_node "
        "ON telemetry(node_id, telemetry_type, observed_at);");
}

void NetworkStore::open()
{
    if (database_ != nullptr)
    {
        return;
    }

    const int result =
        sqlite3_open_v2(databasePath_.c_str(), &database_,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    if (result != SQLITE_OK)
    {
        const std::string detail = sqliteError(database_);
        close();
        throw std::runtime_error("cannot open statistics database '" +
                                 databasePath_ + "': " + detail);
    }
    configureSchema();
}

void NetworkStore::close()
{
    if (database_ != nullptr)
    {
        sqlite3_close(database_);
        database_ = nullptr;
    }
}

void NetworkStore::upsertNode(std::uint32_t nodeId,
                              const std::string &longName,
                              const std::string &shortName,
                              std::int64_t observedAt)
{
    std::lock_guard<std::mutex> lock(mutex_);
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "INSERT INTO nodes(node_id,long_name,short_name,"
        "first_seen_unix,last_seen_unix) VALUES(?,?,?,?,?) "
        "ON CONFLICT(node_id) DO UPDATE SET "
        "long_name=CASE WHEN excluded.long_name<>'' "
        "THEN excluded.long_name ELSE nodes.long_name END,"
        "short_name=CASE WHEN excluded.short_name<>'' "
        "THEN excluded.short_name ELSE nodes.short_name END,"
        "last_seen_unix=MAX(nodes.last_seen_unix,excluded.last_seen_unix)";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare node update: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_int64(statement, 1, static_cast<sqlite3_int64>(nodeId));
    sqlite3_bind_text(statement, 2, longName.c_str(),
                      static_cast<int>(longName.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 3, shortName.c_str(),
                      static_cast<int>(shortName.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement, 4, observedAt);
    sqlite3_bind_int64(statement, 5, observedAt);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE)
    {
        throw std::runtime_error("cannot update node: " + sqliteError(database_));
    }
}

void NetworkStore::recordPacket(std::uint32_t packetId,
                                std::uint32_t fromNodeId,
                                std::uint32_t toNodeId,
                                std::uint32_t channel,
                                int rssi,
                                float snr,
                                std::uint32_t hopLimit,
                                std::int64_t observedAt)
{
    std::lock_guard<std::mutex> lock(mutex_);
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "INSERT INTO packet_events(packet_id,from_node_id,to_node_id,"
        "channel,rssi,snr,hop_limit,observed_at) "
        "VALUES(?,?,?,?,?,?,?,?)";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare packet event: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_int64(statement, 1, packetId);
    sqlite3_bind_int64(statement, 2, fromNodeId);
    sqlite3_bind_int64(statement, 3, toNodeId);
    sqlite3_bind_int64(statement, 4, channel);
    sqlite3_bind_int(statement, 5, rssi);
    sqlite3_bind_double(statement, 6, snr);
    sqlite3_bind_int64(statement, 7, hopLimit);
    sqlite3_bind_int64(statement, 8, observedAt);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE)
    {
        throw std::runtime_error("cannot record packet: " +
                                 sqliteError(database_));
    }
}

void NetworkStore::recordTextMessage(std::uint32_t fromNodeId,
                                     std::uint32_t channel,
                                     std::size_t byteLength,
                                     std::uint32_t portnum,
                                     std::int64_t observedAt)
{
    std::lock_guard<std::mutex> lock(mutex_);
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "INSERT INTO text_messages(from_node_id,channel,byte_length,"
        "portnum,observed_at) VALUES(?,?,?,?,?)";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare text event: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_int64(statement, 1, fromNodeId);
    sqlite3_bind_int64(statement, 2, channel);
    sqlite3_bind_int64(statement, 3, byteLength);
    sqlite3_bind_int64(statement, 4, portnum);
    sqlite3_bind_int64(statement, 5, observedAt);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE)
    {
        throw std::runtime_error("cannot record text message: " +
                                 sqliteError(database_));
    }
}

void NetworkStore::recordPosition(const PositionObservation &observation)
{
    std::lock_guard<std::mutex> lock(mutex_);
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "INSERT INTO position_events(node_id,latitude,longitude,altitude,"
        "observed_at) VALUES(?,?,?,?,?)";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare position event: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_int64(statement, 1, observation.nodeId);
    sqlite3_bind_double(statement, 2, observation.latitude);
    sqlite3_bind_double(statement, 3, observation.longitude);
    sqlite3_bind_double(statement, 4, observation.altitude);
    sqlite3_bind_int64(statement, 5, observation.observedAt);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE)
    {
        throw std::runtime_error("cannot record position: " +
                                 sqliteError(database_));
    }
}

void NetworkStore::recordTelemetry(std::uint32_t nodeId,
                                   const std::string &telemetryType,
                                   double value,
                                   const std::string &unit,
                                   std::int64_t observedAt)
{
    std::lock_guard<std::mutex> lock(mutex_);
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "INSERT INTO telemetry(node_id,telemetry_type,value,unit,observed_at)"
        " VALUES(?,?,?,?,?)";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare telemetry event: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_int64(statement, 1, nodeId);
    sqlite3_bind_text(statement, 2, telemetryType.c_str(),
                      static_cast<int>(telemetryType.size()), SQLITE_TRANSIENT);
    sqlite3_bind_double(statement, 3, value);
    sqlite3_bind_text(statement, 4, unit.c_str(),
                      static_cast<int>(unit.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement, 5, observedAt);
    const int result = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (result != SQLITE_DONE)
    {
        throw std::runtime_error("cannot record telemetry: " +
                                 sqliteError(database_));
    }
}

std::uint64_t NetworkStore::activeNodeCount(std::int64_t since) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (database_ == nullptr)
    {
        throw std::runtime_error("statistics database is not open");
    }
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "SELECT COUNT(DISTINCT from_node_id) FROM packet_events "
        "WHERE observed_at>=?";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare active node query: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_int64(statement, 1, since);
    std::uint64_t count = 0;
    if (sqlite3_step(statement) == SQLITE_ROW)
    {
        count = static_cast<std::uint64_t>(sqlite3_column_int64(statement, 0));
    }
    sqlite3_finalize(statement);
    return count;
}

std::vector<ActiveNode> NetworkStore::activeNodes(std::int64_t since) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (database_ == nullptr)
    {
        throw std::runtime_error("statistics database is not open");
    }

    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "SELECT DISTINCT p.from_node_id, "
        "COALESCE(NULLIF(n.long_name,''),NULLIF(n.short_name,'')) "
        "FROM packet_events p LEFT JOIN nodes n ON n.node_id=p.from_node_id "
        "WHERE p.observed_at>=? ORDER BY p.from_node_id";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare active node list query: " +
                                 sqliteError(database_));
    }

    sqlite3_bind_int64(statement, 1, since);
    std::vector<ActiveNode> result;
    int stepResult = SQLITE_ROW;
    while ((stepResult = sqlite3_step(statement)) == SQLITE_ROW)
    {
        ActiveNode node;
        node.nodeId =
            static_cast<std::uint32_t>(sqlite3_column_int64(statement, 0));
        if (sqlite3_column_type(statement, 1) != SQLITE_NULL)
        {
            const auto *name = reinterpret_cast<const char *>(
                sqlite3_column_text(statement, 1));
            if (name != nullptr)
            {
                node.name = name;
            }
        }
        result.push_back(std::move(node));
    }
    sqlite3_finalize(statement);
    if (stepResult != SQLITE_DONE)
    {
        throw std::runtime_error("cannot read active node list: " +
                                 sqliteError(database_));
    }
    return result;
}

std::uint64_t NetworkStore::textMessageCount(std::uint32_t channel,
                                              std::int64_t since) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (database_ == nullptr)
    {
        throw std::runtime_error("statistics database is not open");
    }
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "SELECT COUNT(*) FROM text_messages "
        "WHERE channel=? AND observed_at>=?";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare channel message query: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_int64(statement, 1, channel);
    sqlite3_bind_int64(statement, 2, since);
    std::uint64_t count = 0;
    if (sqlite3_step(statement) == SQLITE_ROW)
    {
        count = static_cast<std::uint64_t>(sqlite3_column_int64(statement, 0));
    }
    sqlite3_finalize(statement);
    return count;
}

LatestPosition NetworkStore::latestPosition(std::uint32_t nodeId) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (database_ == nullptr)
    {
        throw std::runtime_error("statistics database is not open");
    }
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "SELECT latitude,longitude,altitude,observed_at "
        "FROM position_events WHERE node_id=? "
        "ORDER BY observed_at DESC LIMIT 1";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare position query: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_int64(statement, 1, nodeId);
    LatestPosition result;
    if (sqlite3_step(statement) == SQLITE_ROW)
    {
        result.found = true;
        result.latitude = sqlite3_column_double(statement, 0);
        result.longitude = sqlite3_column_double(statement, 1);
        result.altitude = sqlite3_column_double(statement, 2);
        result.observedAt = sqlite3_column_int64(statement, 3);
    }
    sqlite3_finalize(statement);
    return result;
}

bool NetworkStore::resolveNodeName(const std::string &name,
                                   std::uint32_t &nodeId) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (database_ == nullptr)
    {
        throw std::runtime_error("statistics database is not open");
    }
    sqlite3_stmt *statement = nullptr;
    const char *sql =
        "SELECT node_id FROM nodes "
        "WHERE lower(long_name)=lower(?) OR lower(short_name)=lower(?) "
        "LIMIT 1";
    if (sqlite3_prepare_v2(database_, sql, -1, &statement, nullptr) != SQLITE_OK)
    {
        throw std::runtime_error("cannot prepare node name query: " +
                                 sqliteError(database_));
    }
    sqlite3_bind_text(statement, 1, name.c_str(),
                      static_cast<int>(name.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, name.c_str(),
                      static_cast<int>(name.size()), SQLITE_TRANSIENT);
    bool found = false;
    if (sqlite3_step(statement) == SQLITE_ROW)
    {
        nodeId = static_cast<std::uint32_t>(sqlite3_column_int64(statement, 0));
        found = true;
    }
    sqlite3_finalize(statement);
    return found;
}

void NetworkStore::cleanup(std::int64_t olderThan)
{
    std::lock_guard<std::mutex> lock(mutex_);
    char sql[512];
    std::snprintf(sql, sizeof(sql),
                  "DELETE FROM packet_events WHERE observed_at<%lld;"
                  "DELETE FROM text_messages WHERE observed_at<%lld;"
                  "DELETE FROM position_events WHERE observed_at<%lld;"
                  "DELETE FROM telemetry WHERE observed_at<%lld;",
                  static_cast<long long>(olderThan),
                  static_cast<long long>(olderThan),
                  static_cast<long long>(olderThan),
                  static_cast<long long>(olderThan));
    execute(sql);
}

}
