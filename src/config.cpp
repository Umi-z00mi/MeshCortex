#include "meshcortex/config.hpp"

#include <algorithm>
#include <fstream>
#include <limits>
#include <set>
#include <stdexcept>

namespace meshcortex
{
namespace
{

std::string trim(const std::string &value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
    {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

unsigned long long parseUnsigned(const std::string &value,
                                 const std::string &key,
                                 std::size_t lineNumber)
{
    if (value.empty() ||
        !std::all_of(value.begin(), value.end(), [](char character)
                     { return character >= '0' && character <= '9'; }))
    {
        throw std::runtime_error("invalid value for '" + key + "' at line " +
                                 std::to_string(lineNumber));
    }

    std::size_t parsedLength = 0;
    unsigned long long parsed = 0;
    try
    {
        parsed = std::stoull(value, &parsedLength);
    }
    catch (const std::out_of_range &)
    {
        throw std::runtime_error("value for '" + key + "' is too large at line " +
                                 std::to_string(lineNumber));
    }
    if (parsedLength != value.size())
    {
        throw std::runtime_error("invalid value for '" + key + "' at line " +
                                 std::to_string(lineNumber));
    }
    return parsed;
}

std::size_t parseSize(const std::string &value,
                      const std::string &key,
                      std::size_t lineNumber)
{
    const auto parsed = parseUnsigned(value, key, lineNumber);
    if (parsed > std::numeric_limits<std::size_t>::max())
    {
        throw std::runtime_error("value for '" + key + "' is too large");
    }
    return static_cast<std::size_t>(parsed);
}

std::uint16_t parsePort(const std::string &value,
                        const std::string &key,
                        std::size_t lineNumber)
{
    const auto port = parseUnsigned(value, key, lineNumber);
    if (port == 0 || port > std::numeric_limits<std::uint16_t>::max())
    {
        throw std::runtime_error(key + " must be 1..65535");
    }
    return static_cast<std::uint16_t>(port);
}

bool parseBoolean(const std::string &value,
                  const std::string &key,
                  std::size_t lineNumber)
{
    if (value == "true")
    {
        return true;
    }
    if (value == "false")
    {
        return false;
    }
    throw std::runtime_error("invalid boolean value for '" + key +
                             "' at line " + std::to_string(lineNumber));
}

}

Config Config::load(const std::string &path)
{
    std::ifstream input(path);
    if (!input)
    {
        throw std::runtime_error("cannot open config file: " + path);
    }

    Config config;
    std::set<std::string> seenKeys;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line))
    {
        ++lineNumber;
        line = trim(line);
        if (line.empty() || line.front() == '#')
        {
            continue;
        }

        const auto separator = line.find('=');
        if (separator == std::string::npos)
        {
            throw std::runtime_error("expected key=value at line " +
                                     std::to_string(lineNumber));
        }

        const auto key = trim(line.substr(0, separator));
        const auto value = trim(line.substr(separator + 1));
        if (key.empty() || value.empty())
        {
            throw std::runtime_error("empty key or value at line " +
                                     std::to_string(lineNumber));
        }
        if (!seenKeys.insert(key).second)
        {
            throw std::runtime_error("duplicate config key '" + key +
                                     "' at line " + std::to_string(lineNumber));
        }

        if (key == "mesh_backend")
        {
            config.meshBackend = value;
        }
        else if (key == "meshtastic_host")
        {
            config.meshtasticHost = value;
        }
        else if (key == "meshtastic_port")
        {
            config.meshtasticPort = parsePort(value, key, lineNumber);
        }
        else if (key == "meshcore_host")
        {
            config.meshcoreHost = value;
        }
        else if (key == "meshcore_port")
        {
            config.meshcorePort = parsePort(value, key, lineNumber);
        }
        else if (key == "channel_index")
        {
            const auto channel = parseUnsigned(value, key, lineNumber);
            if (channel > std::numeric_limits<std::uint8_t>::max())
            {
                throw std::runtime_error("channel_index is too large");
            }
            config.channelIndex = static_cast<std::uint8_t>(channel);
        }
        else if (key == "ollama_url")
        {
            config.ollamaUrl = value;
        }
        else if (key == "ollama_model")
        {
            config.ollamaModel = value;
        }
        else if (key == "trigger_word")
        {
            config.triggerWord = value;
        }
        else if (key == "system_prompt")
        {
            config.systemPrompt = value;
        }
        else if (key == "worker_count")
        {
            config.workerCount = parseSize(value, key, lineNumber);
        }
        else if (key == "max_queue_size")
        {
            config.maxQueueSize = parseSize(value, key, lineNumber);
        }
        else if (key == "max_prompt_length")
        {
            config.maxPromptLength = parseSize(value, key, lineNumber);
        }
        else if (key == "max_response_length")
        {
            config.maxResponseLength = parseSize(value, key, lineNumber);
        }
        else if (key == "max_packet_size")
        {
            config.maxPacketSize = parseSize(value, key, lineNumber);
        }
        else if (key == "packet_delay_ms")
        {
            const auto delay = parseUnsigned(value, key, lineNumber);
            if (delay > std::numeric_limits<std::uint32_t>::max())
            {
                throw std::runtime_error("packet_delay_ms is too large");
            }
            config.packetDelayMs = static_cast<std::uint32_t>(delay);
        }
        else if (key == "ollama_timeout_seconds")
        {
            const auto timeout = parseUnsigned(value, key, lineNumber);
            if (timeout > static_cast<unsigned long long>(
                               std::numeric_limits<long>::max()))
            {
                throw std::runtime_error("ollama_timeout_seconds is too large");
            }
            config.ollamaTimeoutSeconds = static_cast<long>(timeout);
        }
        else if (key == "statistics_enabled")
        {
            config.statisticsEnabled =
                parseBoolean(value, key, lineNumber);
        }
        else if (key == "statistics_database")
        {
            config.statisticsDatabase = value;
        }
        else if (key == "statistics_retention_days")
        {
            config.statisticsRetentionDays =
                parseSize(value, key, lineNumber);
        }
        else if (key == "statistics_event_queue_size")
        {
            config.statisticsEventQueueSize =
                parseSize(value, key, lineNumber);
        }
        else if (key == "message_log_enabled")
        {
            config.messageLogEnabled = parseBoolean(value, key, lineNumber);
        }
        else if (key == "message_log_database")
        {
            config.messageLogDatabase = value;
        }
        else if (key == "web_enabled")
        {
            config.webEnabled = parseBoolean(value, key, lineNumber);
        }
        else if (key == "web_bind")
        {
            config.webBind = value;
        }
        else if (key == "web_port")
        {
            config.webPort = parsePort(value, key, lineNumber);
        }
        else if (key == "web_password")
        {
            config.webPassword = value;
        }
        else if (key == "gps_enabled")
        {
            config.gpsEnabled = parseBoolean(value, key, lineNumber);
        }
        else if (key == "gps_host")
        {
            config.gpsHost = value;
        }
        else if (key == "gps_port")
        {
            config.gpsPort = parsePort(value, key, lineNumber);
        }
        else
        {
            throw std::runtime_error("unknown config key '" + key +
                                     "' at line " + std::to_string(lineNumber));
        }
    }
    if (input.bad())
    {
        throw std::runtime_error("error reading config file: " + path);
    }

    config.validate();
    return config;
}

void Config::validate() const
{
    if ((webEnabled || gpsEnabled) && !messageLogEnabled)
    {
        throw std::runtime_error("web_enabled and gps_enabled require message_log_enabled");
    }
    if (meshBackend != "meshtastic" && meshBackend != "meshcore")
    {
        throw std::runtime_error("mesh_backend must be meshtastic or meshcore");
    }
    if (meshBackend == "meshcore" && (meshcoreHost.empty() || maxPacketSize > 150))
    {
        throw std::runtime_error("MeshCore needs meshcore_host and max_packet_size of at most 150");
    }
    if (meshtasticHost.empty() || ollamaModel.empty() || triggerWord.empty() ||
        systemPrompt.empty())
    {
        throw std::runtime_error("host, model, trigger, and system prompt must not be empty");
    }
    if (ollamaUrl.rfind("http://", 0) != 0 &&
        ollamaUrl.rfind("https://", 0) != 0)
    {
        throw std::runtime_error("ollama_url must use http:// or https://");
    }
    if (channelIndex > 7)
    {
        throw std::runtime_error("channel_index must be in the range 0..7");
    }
    if (workerCount == 0 || workerCount > 32)
    {
        throw std::runtime_error("worker_count must be in the range 1..32");
    }
    if (maxQueueSize == 0 || maxQueueSize > 10000)
    {
        throw std::runtime_error("max_queue_size must be in the range 1..10000");
    }
    if (maxPromptLength == 0 || maxPromptLength > 4096)
    {
        throw std::runtime_error("max_prompt_length must be in the range 1..4096");
    }
    if (maxResponseLength < 4 || maxResponseLength > 4096 ||
        maxPacketSize < 32 || maxPacketSize > 479)
    {
        throw std::runtime_error("max_response_length must be 4..4096 bytes and max_packet_size must be 32..479 bytes");
    }
    if (packetDelayMs > 300000)
    {
        throw std::runtime_error("packet_delay_ms must not exceed 300000");
    }
    if (ollamaTimeoutSeconds <= 0 || ollamaTimeoutSeconds > 3600)
    {
        throw std::runtime_error("ollama_timeout_seconds must be in the range 1..3600");
    }
    if (statisticsDatabase.empty() || statisticsRetentionDays == 0 ||
        statisticsRetentionDays > 3650 ||
        statisticsEventQueueSize == 0 ||
        statisticsEventQueueSize > 100000)
    {
        throw std::runtime_error("statistics settings are invalid");
    }
}

}
