#include "meshcortex/worker_pool.hpp"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>

#include "meshcortex/log.hpp"
#include "meshcortex/statistics_query.hpp"

namespace meshcortex
{

WorkerPool::WorkerPool(MessageQueue<AIRequest> &requests,
                       MessageQueue<AIResponse> &responses,
                       const OllamaClient &ollama,
                       const NetworkStore *networkStore,
                       bool statisticsEnabled)
    : requests_(requests),
      responses_(responses),
      ollama_(ollama),
      networkStore_(networkStore),
      statisticsEnabled_(statisticsEnabled)
{
}

WorkerPool::~WorkerPool()
{
    stop();
}

void WorkerPool::start(std::size_t workerCount)
{
    if (!workers_.empty())
    {
        throw std::runtime_error("worker pool has already been started");
    }
    if (workerCount == 0)
    {
        throw std::invalid_argument("worker count must be greater than zero");
    }

    try
    {
        for (std::size_t index = 0; index < workerCount; ++index)
        {
            workers_.emplace_back(&WorkerPool::workerLoop, this);
        }
    }
    catch (...)
    {
        requests_.close(true);
        for (auto &worker : workers_)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }
        throw;
    }
    logInfo("Started " + std::to_string(workers_.size()) + " AI worker(s)");
}

void WorkerPool::stop()
{
    requests_.close(true);
    for (auto &worker : workers_)
    {
        if (worker.joinable())
        {
            worker.join();
        }
    }
    workers_.clear();
}

void WorkerPool::workerLoop()
{
    AIRequest request{};
    while (requests_.pop(request))
    {
        AIResponse response{request.destination, {}};
        try
        {
            std::string prompt = request.prompt;
            if (statisticsEnabled_ && networkStore_ != nullptr)
            {
                try
                {
                    StatisticsQuery query(*networkStore_);
                    const auto now = std::chrono::duration_cast<
                                         std::chrono::seconds>(
                                         std::chrono::system_clock::now()
                                             .time_since_epoch())
                                         .count();
                    const auto directResponse =
                        query.buildDirectResponse(request.prompt, now);
                    if (directResponse)
                    {
                        response.text = *directResponse;
                        logDebug("Answered active-node list from verified network statistics");
                    }
                    else
                    {
                        const auto facts =
                            query.buildFacts(request.prompt, now);
                        if (facts)
                        {
                            prompt = *facts;
                            logDebug("Attached verified network statistics to Ollama prompt");
                        }
                    }
                }
                catch (const std::exception &error)
                {
                    logWarning(std::string("Network statistics query failed: ") +
                               error.what());
                }
            }
            if (response.text.empty())
            {
                response.text = ollama_.generate(prompt);
            }
        }
        catch (const std::exception &error)
        {
            logError(std::string("Ollama request failed: ") + error.what());
            response.text = "AI temporarily unavailable";
        }

        if (!responses_.push(std::move(response)))
        {
            logWarning("AI response queue is full or closed; response dropped");
        }
    }
}

}
