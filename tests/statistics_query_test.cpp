#include "meshcortex/network_store.hpp"
#include "meshcortex/statistics_query.hpp"

#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{

constexpr const char *databasePath = "statistics-query-test.sqlite3";

void require(bool condition, const std::string &message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

}

int main()
{
    std::remove(databasePath);
    std::remove((std::string(databasePath) + "-wal").c_str());
    std::remove((std::string(databasePath) + "-shm").c_str());

    try
    {
        meshcortex::NetworkStore store(databasePath);
        store.open();

        const std::int64_t now = 1704067500;
        store.upsertNode(0xfbafd26, "UmiZoomi", "Umi", now);
        store.upsertNode(0xdd3adafc, "Od.UA in Sofia", "OdUA", now);
        store.recordPacket(1, 0xdd3adafc, 0xffffffff, 0,
                           -80, 9.0f, 3, now - 3600);
        store.recordPacket(2, 0xfbafd26, 0xdd3adafc, 0,
                           -95, 4.0f, 2, now - 1800);
        store.recordPacket(3, 0x123456, 0xffffffff, 0,
                           -101, 2.0f, 4, now - 900);
        store.recordTextMessage(0xfbafd26, 0, 84, 1, now - 100);
        store.recordPosition({
            0xfbafd26,
            42.6977,
            23.3219,
            550,
            now - 100});

        meshcortex::StatisticsQuery query(store);

        const auto active =
            query.buildFacts("How many nodes were active in the last 24 hours?",
                             now);
        require(active &&
                    active->find("active_nodes: 3") != std::string::npos,
                "24-hour active node intent should return three nodes");

        const auto russianAvailable =
            query.buildFacts("Какие узлы доступны?", now);
        require(russianAvailable &&
                    russianAvailable->find("active_nodes: 3") !=
                        std::string::npos &&
                    russianAvailable->find("do not invent") !=
                        std::string::npos,
                "available-node intent should use verified 24-hour facts");

        const auto activeNodeList =
            query.buildDirectResponse("Какие узлы доступны?", now);
        require(activeNodeList &&
                    activeNodeList->find("UmiZoomi") != std::string::npos &&
                    activeNodeList->find("Od.UA in Sofia") !=
                        std::string::npos &&
                    activeNodeList->find("0x123456") != std::string::npos &&
                    activeNodeList->find("Node 1") == std::string::npos,
                "available-node list should use stored names and ID fallback: " +
                    (activeNodeList ? *activeNodeList : "no match"));

        const auto channel =
            query.buildFacts("How many messages were in channel 0 today?",
                             now);
        require(channel &&
                    channel->find("channel: 0") != std::string::npos &&
                    channel->find("message_count: 1") != std::string::npos,
                "channel intent should return today's message count");

        const auto position =
            query.buildFacts("Where is UmiZoomi?", now);
        require(position &&
                    position->find("latitude: 42.6977") != std::string::npos &&
                    position->find("longitude: 23.3219") != std::string::npos,
                "position intent should return the latest stored coordinates");

        const auto unknown =
            query.buildFacts("Tell me a general mesh joke", now);
        require(!unknown,
                "unsupported prompts should fall back to normal Ollama handling");

        store.close();
        std::remove(databasePath);
        std::remove((std::string(databasePath) + "-wal").c_str());
        std::remove((std::string(databasePath) + "-shm").c_str());
    }
    catch (const std::exception &error)
    {
        std::remove(databasePath);
        std::remove((std::string(databasePath) + "-wal").c_str());
        std::remove((std::string(databasePath) + "-shm").c_str());
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
