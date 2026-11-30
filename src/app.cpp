#include "meshcortex/app.hpp"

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
      router_(requests_,
              config_.triggerWord,
              config_.channelIndex,
              config_.maxPromptLength),
      ollama_(config_.ollamaUrl,
              config_.ollamaModel,
              config_.systemPrompt,
              config_.maxResponseLength,
              config_.ollamaTimeoutSeconds),
      workers_(requests_, responses_, ollama_),
      responseSender_(responses_,
                      meshtastic_,
                      config_.maxPacketSize,
                      config_.packetDelayMs)
{
}

void App::run(const volatile std::sig_atomic_t &stopRequested)
{
    meshtastic_.connect();
    workers_.start(config_.workerCount);
    responseSender_.start();

    try
    {
        meshtastic_.run(
            [this](const meshtastic::MeshPacket &packet, std::uint32_t myNode)
            {
                router_.handlePacket(packet, myNode);
            },
            stopRequested);
    }
    catch (...)
    {
        stopComponents();
        meshtastic_.close();
        throw;
    }

    stopComponents();
    meshtastic_.close();
    logInfo("MeshCortex stopped");
}

void App::stopComponents()
{
    workers_.stop();
    responseSender_.stop();
}

}
