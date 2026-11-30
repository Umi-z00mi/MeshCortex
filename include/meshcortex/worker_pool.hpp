#pragma once

#include <cstddef>
#include <thread>
#include <vector>

#include "meshcortex/message.hpp"
#include "meshcortex/message_queue.hpp"
#include "meshcortex/ollama_client.hpp"

namespace meshcortex
{

class WorkerPool
{
public:
    WorkerPool(MessageQueue<AIRequest> &requests,
               MessageQueue<AIResponse> &responses,
               const OllamaClient &ollama);
    ~WorkerPool();

    WorkerPool(const WorkerPool &) = delete;
    WorkerPool &operator=(const WorkerPool &) = delete;

    void start(std::size_t workerCount);
    void stop();

private:
    void workerLoop();

    MessageQueue<AIRequest> &requests_;
    MessageQueue<AIResponse> &responses_;
    const OllamaClient &ollama_;
    std::vector<std::thread> workers_;
};

}
