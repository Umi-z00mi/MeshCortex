#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace meshcortex
{

struct Config
{
    std::string meshBackend{"meshtastic"};
    std::string meshtasticHost{"127.0.0.1"};
    std::uint16_t meshtasticPort{4403};
    std::string meshcoreHost{"127.0.0.1"};
    std::uint16_t meshcorePort{5000};
    std::uint8_t channelIndex{0};
    std::string ollamaUrl{"http://127.0.0.1:11434/api/generate"};
    std::string ollamaModel{"gemma3:4b"};
    std::string triggerWord{"!ai"};
    std::string systemPrompt{
        "Ти си приятелски настроен и полезен AI асистент в Meshtastic LoRa mesh "
        "мрежа. Винаги говори на български. Отговаряй кратко и ясно, без Markdown."};
    std::size_t workerCount{2};
    std::size_t maxQueueSize{10};
    std::size_t maxPromptLength{300};
    std::size_t maxResponseLength{150};
    std::size_t maxPacketSize{180};
    std::uint32_t packetDelayMs{3000};
    long ollamaTimeoutSeconds{180};
    bool statisticsEnabled{true};
    std::string statisticsDatabase{"/var/lib/meshcortex/statistics.sqlite3"};
    std::size_t statisticsRetentionDays{30};
    std::size_t statisticsEventQueueSize{1000};
    bool messageLogEnabled{true};
    std::string messageLogDatabase{"/var/lib/meshcortex/messages.sqlite3"};
    bool webEnabled{false};
    std::string webBind{"127.0.0.1"};
    std::uint16_t webPort{8080};
    std::string webPassword{};
    bool gpsEnabled{false};
    std::string gpsHost{"127.0.0.1"};
    std::uint16_t gpsPort{2947};

    static Config load(const std::string &path);
    void validate() const;
};

}
