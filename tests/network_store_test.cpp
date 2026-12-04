#include "meshcortex/network_store.hpp"

#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{

constexpr const char *databasePath = "network-store-test.sqlite3";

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

        store.upsertNode(0xdd3adafc, "Od.UA in Sofia", "OdUA", 100);
        store.upsertNode(0xfbafd26, "UmiZoomi", "Umi", 100);
        store.recordPacket(0x1234, 0xdd3adafc, 0xffffffff, 0,
                           -80, 9.5f, 3, 100);
        store.recordPacket(0x5678, 0xfbafd26, 0xdd3adafc, 0,
                           -95, 4.0f, 2, 200);
        store.recordTextMessage(0xfbafd26, 0, 84, 1, 200);
        store.recordTextMessage(0xfbafd26, 0, 60, 1, 300);
        store.recordPosition({
            0xfbafd26,
            42.6977,
            23.3219,
            550,
            300});

        require(store.activeNodeCount(50) == 2,
                "active node count should include two packet senders");
        require(store.textMessageCount(0, 150) == 2,
                "channel message count should include two recent messages");

        const auto position = store.latestPosition(0xfbafd26);
        require(position.found &&
                    position.latitude > 42.69 &&
                    position.latitude < 42.70 &&
                    position.longitude > 23.32 &&
                    position.longitude < 23.33,
                "latest position should return stored coordinates");

        store.cleanup(250);
        require(store.textMessageCount(0, 0) == 1,
                "retention cleanup should remove old text messages");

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
