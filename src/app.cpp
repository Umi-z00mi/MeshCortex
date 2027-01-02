#include "meshcortex/app.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

#include "meshtastic/portnums.pb.h"
#include "meshcortex/log.hpp"

namespace meshcortex
{

App::App(Config config)
    : config_(std::move(config)),
      requests_(config_.maxQueueSize),
      responses_(config_.maxQueueSize),
      web_(messageLog_,
           config_.webBind,
           config_.webPort,
           config_.webPassword),
      gps_(config_.gpsHost,
           config_.gpsPort,
           [this](double latitude, double longitude)
           {
               // The position is approximate on purpose: about 100 metres.
               messageLog_.setPosition({std::round(latitude * 1000) / 1000,
                                        std::round(longitude * 1000) / 1000});
           }),
      meshtastic_(config_.meshtasticHost,
                  config_.meshtasticPort,
                  config_.channelIndex),
      meshcore_(config_.meshcoreHost,
                config_.meshcorePort,
                config_.channelIndex),
      networkStore_(config_.statisticsDatabase),
      statisticsCollector_(networkStore_,
                           config_.statisticsEventQueueSize),
      router_(requests_,
              config_.triggerWord,
              config_.channelIndex,
              config_.maxPromptLength),
      ollama_(config_.ollamaUrl,
              config_.ollamaModel,
              config_.systemPrompt,
              config_.maxResponseLength,
              config_.ollamaTimeoutSeconds),
      workers_(requests_, responses_, ollama_,
               &networkStore_,
               config_.statisticsEnabled && !useMeshCore()),
      responseSender_(responses_,
                      [this](const std::string &text, NodeAddress destination)
                      { sendText(text, destination); },
                      config_.maxPacketSize,
                      config_.packetDelayMs)
{
}

bool App::useMeshCore() const
{
    return config_.meshBackend == "meshcore";
}

// History and web failures must not stop the bot.
void App::startHistory()
{
    if (!config_.messageLogEnabled)
    {
        return;
    }
    try
    {
        messageLog_.open(config_.messageLogDatabase);
        if (config_.gpsEnabled)
        {
            gps_.start();
        }
        if (config_.webEnabled)
        {
            web_.start();
        }
    }
    catch (const std::exception &error)
    {
        logError(std::string("Message history problem: ") + error.what());
    }
}

void App::sendText(const std::string &text, NodeAddress destination)
{
    const bool isChannel = useMeshCore() && (destination & channelAddress) != 0;
    if (useMeshCore())
    {
        meshcore_.sendText(text, destination);
    }
    else
    {
        meshtastic_.sendText(text, static_cast<std::uint32_t>(destination));
    }
    messageLog_.add(
        true,
        isChannel ? messageLog_.channelName(config_.channelIndex) : "",
        isChannel ? "all" : messageLog_.nameFor(destination),
        text);
}

void App::run(const volatile std::sig_atomic_t &stopRequested)
{
    // Network statistics are built on Meshtastic packets only.
    if (config_.statisticsEnabled && !useMeshCore())
    {
        try
        {
            networkStore_.open();
            const auto now = std::chrono::duration_cast<
                                 std::chrono::seconds>(
                                 std::chrono::system_clock::now()
                                     .time_since_epoch())
                                 .count();
            networkStore_.cleanup(
                now - static_cast<std::int64_t>(
                          config_.statisticsRetentionDays * 24 * 60 * 60));
            statisticsCollector_.start();
            statisticsActive_ = true;
            logInfo("Started network statistics collection");
        }
        catch (const std::exception &error)
        {
            logError(std::string("Network statistics disabled: ") + error.what());
        }
    }

    startHistory();
    if (useMeshCore())
    {
        meshcore_.connect();
    }
    else
    {
        meshtastic_.connect();
    }
    workers_.start(config_.workerCount);
    responseSender_.start();

    try
    {
        if (useMeshCore())
        {
            runMeshCore(stopRequested);
        }
        else
        {
            runMeshtastic(stopRequested);
        }
    }
    catch (...)
    {
        shutdown();
        throw;
    }

    shutdown();
    logInfo("MeshCortex stopped");
}

void App::runMeshCore(const volatile std::sig_atomic_t &stopRequested)
{
    meshcore_.run(
        [this](const meshcore::TextMessage &message, bool isBacklog)
        {
            if (!message.isChannel)
            {
                messageLog_.add(false, "",
                                messageLog_.nameFor(message.senderPrefix),
                                message.text, message.snr, message.hops);
                if (!isBacklog)
                {
                    router_.handleText(message.senderPrefix, message.text,
                                       true, 0);
                }
                return;
            }
            // Channel text is "sender: message".
            const auto separator = message.text.find(": ");
            const bool named = separator != std::string::npos;
            const auto text = named ? message.text.substr(separator + 2)
                                    : message.text;
            messageLog_.add(false,
                            messageLog_.channelName(message.channel),
                            named ? message.text.substr(0, separator) : "?",
                            text, message.snr, message.hops);
            if (!isBacklog)
            {
                router_.handleText(channelAddress, text, false,
                                   message.channel);
            }
        },
        [this](const meshcore::Contact &contact)
        {
            messageLog_.setName(contact.address, contact.name);
            if ((contact.address & channelAddress) == 0)
            {
                messageLog_.saveNode({contact.address, contact.name,
                                      contact.type, "", contact.latitude,
                                      contact.longitude},
                                     contact.lastAdvert);
            }
        },
        stopRequested);
}

void App::runMeshtastic(const volatile std::sig_atomic_t &stopRequested)
{
    meshtastic_.run(
        [this](const meshtastic::MeshPacket &packet, std::uint32_t myNode)
        {
            if (statisticsActive_)
            {
                statisticsCollector_.recordPacket(packet);
            }
            if (packet.has_decoded() &&
                packet.decoded().portnum() == meshtastic::TEXT_MESSAGE_APP &&
                packet.from() != myNode)
            {
                messageLog_.add(false,
                                packet.to() != myNode
                                    ? messageLog_.channelName(packet.channel())
                                    : "",
                                messageLog_.nameFor(packet.from()),
                                packet.decoded().payload());
            }
            router_.handlePacket(packet, myNode);
        },
        [this](const meshtastic::NodeInfo &nodeInfo)
        {
            if (nodeInfo.has_user())
            {
                messageLog_.setName(nodeInfo.num(),
                                    nodeInfo.user().long_name());
            }
            if (statisticsActive_)
            {
                statisticsCollector_.recordNode(nodeInfo);
            }
        },
        stopRequested);
}

void App::shutdown()
{
    stopComponents();
    web_.stop();
    gps_.stop();
    meshtastic_.close();
    meshcore_.close();
    if (statisticsActive_)
    {
        statisticsCollector_.stop();
        networkStore_.close();
    }
}

void App::stopComponents()
{
    workers_.stop();
    responseSender_.stop();
}

}
