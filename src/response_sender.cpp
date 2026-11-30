#include "meshcortex/response_sender.hpp"

#include <chrono>
#include <string>

#include "meshcortex/log.hpp"
#include "meshcortex/text_utils.hpp"

namespace meshcortex
{

ResponseSender::ResponseSender(MessageQueue<AIResponse> &responses,
                               MeshtasticClient &meshtastic,
                               std::size_t maxPacketSize,
                               std::uint32_t packetDelayMs)
    : responses_(responses),
      meshtastic_(meshtastic),
      maxPacketSize_(maxPacketSize),
      packetDelayMs_(packetDelayMs)
{
}

ResponseSender::~ResponseSender()
{
    stop();
}

void ResponseSender::start()
{
    if (thread_.joinable())
    {
        return;
    }
    thread_ = std::thread(&ResponseSender::sendLoop, this);
}

void ResponseSender::stop()
{
    responses_.close();
    if (thread_.joinable())
    {
        thread_.join();
    }
}

void ResponseSender::sendLoop()
{
    AIResponse response{};
    while (responses_.pop(response))
    {
        try
        {
            sendResponse(response);
        }
        catch (const std::exception &error)
        {
            logError(std::string("Meshtastic response send failed: ") +
                     error.what());
        }
    }
}

void ResponseSender::sendResponse(const AIResponse &response)
{
    constexpr std::size_t labelReserve = 16;
    const auto chunks = splitUtf8(response.text, maxPacketSize_ - labelReserve);
    if (chunks.empty())
    {
        logWarning("Skipping an empty or unsplittable AI response");
        return;
    }

    for (std::size_t index = 0; index < chunks.size(); ++index)
    {
        std::string text = chunks[index];
        if (chunks.size() > 1)
        {
            text = "[" + std::to_string(index + 1) + "/" +
                   std::to_string(chunks.size()) + "] " + text;
        }
        meshtastic_.sendText(text, response.destination);
        logInfo("Sent response packet " + std::to_string(index + 1) + "/" +
                std::to_string(chunks.size()));

        if (index + 1 < chunks.size() && packetDelayMs_ > 0)
        {
            std::this_thread::sleep_for(
                std::chrono::milliseconds(packetDelayMs_));
        }
    }
}

}
