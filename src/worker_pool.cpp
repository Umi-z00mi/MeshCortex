#include "meshcortex/worker_pool.hpp"

#include <stdexcept>
#include <string>

#include "meshcortex/log.hpp"

namespace meshcortex
{

WorkerPool::WorkerPool(MessageQueue<AIRequest> &requests,
                       MessageQueue<AIResponse> &responses,
                       const OllamaClient &ollama)
    : requests_(requests),
      responses_(responses),
      ollama_(ollama)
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
            response.text = ollama_.generate(request.prompt);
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
