#include "meshcortex/config.hpp"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace
{

constexpr const char *configPath = "meshcortex-test.conf";

void require(bool condition, const std::string &message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

void writeConfig(const std::string &contents)
{
    std::ofstream output(configPath);
    if (!output)
    {
        throw std::runtime_error("could not write test config");
    }
    output << contents;
}

}

int main()
{
    try
    {
        writeConfig("meshtastic_host=localhost\n"
                    "meshtastic_port=4410\n"
                    "trigger_word=?ai\n"
                    "worker_count=3\n");
        const auto config = meshcortex::Config::load(configPath);
        require(config.meshtasticHost == "localhost" &&
                    config.meshtasticPort == 4410 &&
                    config.triggerWord == "?ai" &&
                    config.workerCount == 3,
                "config values should override defaults");

        writeConfig("unknown_key=value\n");
        bool rejectedUnknownKey = false;
        try
        {
            (void)meshcortex::Config::load(configPath);
        }
        catch (const std::runtime_error &)
        {
            rejectedUnknownKey = true;
        }
        require(rejectedUnknownKey, "unknown config keys should be rejected");

        writeConfig("worker_count=0\n");
        bool rejectedInvalidValue = false;
        try
        {
            (void)meshcortex::Config::load(configPath);
        }
        catch (const std::runtime_error &)
        {
            rejectedInvalidValue = true;
        }
        require(rejectedInvalidValue, "invalid config values should be rejected");

        writeConfig("max_packet_size=479\n");
        const auto maximumPacketConfig = meshcortex::Config::load(configPath);
        require(maximumPacketConfig.maxPacketSize == 479,
                "packet text limit should accept the maximum safe size");

        writeConfig("max_packet_size=480\n");
        bool rejectedOversizedPacket = false;
        try
        {
            (void)meshcortex::Config::load(configPath);
        }
        catch (const std::runtime_error &)
        {
            rejectedOversizedPacket = true;
        }
        require(rejectedOversizedPacket,
                "packet text limit should leave room for the protobuf envelope");

        writeConfig("statistics_enabled=true\n"
                    "statistics_database=/tmp/meshcortex.sqlite3\n"
                    "statistics_retention_days=45\n"
                    "statistics_event_queue_size=500\n");
        const auto statisticsConfig = meshcortex::Config::load(configPath);
        require(statisticsConfig.statisticsEnabled &&
                    statisticsConfig.statisticsDatabase ==
                        "/tmp/meshcortex.sqlite3" &&
                    statisticsConfig.statisticsRetentionDays == 45 &&
                    statisticsConfig.statisticsEventQueueSize == 500,
                "statistics settings should override defaults");
        std::remove(configPath);
    }
    catch (const std::exception &error)
    {
        std::remove(configPath);
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
