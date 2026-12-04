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
               &networkStore_, config_.statisticsEnabled),
      responseSender_(responses_,
                      meshtastic_,
                      config_.maxPacketSize,
                      config_.packetDelayMs)
{
}

void App::run(const volatile std::sig_atomic_t &stopRequested)
{
    if (config_.statisticsEnabled)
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

    meshtastic_.connect();
    workers_.start(config_.workerCount);
    responseSender_.start();

    try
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
    catch (...)
    {
        stopComponents();
        meshtastic_.close();
        if (statisticsActive_)
        {
            statisticsCollector_.stop();
            networkStore_.close();
        }
        throw;
    }

    stopComponents();
    meshtastic_.close();
    if (statisticsActive_)
    {
        statisticsCollector_.stop();
        networkStore_.close();
    }
    logInfo("MeshCortex stopped");
}

void App::stopComponents()
{
    workers_.stop();
    responseSender_.stop();
}

}
