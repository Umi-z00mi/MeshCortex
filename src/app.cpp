#include "meshcortex/app.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

#include "meshcortex/log.hpp"

namespace meshcortex
{

App::App(Config config)
    : config_(std::move(config)),
      requests_(config_.maxQueueSize),
      responses_(config_.maxQueueSize),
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

void App::sendText(const std::string &text, NodeAddress destination)
{
    if (useMeshCore())
    {
        meshcore_.sendText(text, destination);
    }
    else
    {
        meshtastic_.sendText(text, static_cast<std::uint32_t>(destination));
    }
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
        [this](const meshcore::TextMessage &message)
        {
            if (!message.isChannel)
            {
                router_.handleText(message.senderPrefix, message.text,
                                   true, 0);
                return;
            }
            // Channel text is "sender: message".
            const auto separator = message.text.find(": ");
            const auto text = separator == std::string::npos
                                  ? message.text
                                  : message.text.substr(separator + 2);
            router_.handleText(channelAddress, text, false, message.channel);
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
            router_.handlePacket(packet, myNode);
        },
        [this](const meshtastic::NodeInfo &nodeInfo)
        {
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
