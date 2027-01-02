#pragma once

#include <csignal>
#include <string>

#include "meshcortex/config.hpp"
#include "meshcortex/gps_client.hpp"
#include "meshcortex/meshcore_client.hpp"
#include "meshcortex/message.hpp"
#include "meshcortex/message_log.hpp"
#include "meshcortex/message_queue.hpp"
#include "meshcortex/message_router.hpp"
#include "meshcortex/meshtastic_client.hpp"
#include "meshcortex/network_store.hpp"
#include "meshcortex/ollama_client.hpp"
#include "meshcortex/response_sender.hpp"
#include "meshcortex/statistics_collector.hpp"
#include "meshcortex/web_server.hpp"
#include "meshcortex/worker_pool.hpp"

namespace meshcortex
{

class App
{
public:
    explicit App(Config config);
    void run(const volatile std::sig_atomic_t &stopRequested);

private:
    bool useMeshCore() const;
    void startHistory();
    void sendText(const std::string &text, NodeAddress destination);
    void runMeshCore(const volatile std::sig_atomic_t &stopRequested);
    void runMeshtastic(const volatile std::sig_atomic_t &stopRequested);
    void shutdown();
    void stopComponents();

    Config config_;
    MessageQueue<AIRequest> requests_;
    MessageQueue<AIResponse> responses_;
    MessageLog messageLog_;
    WebServer web_;
    GpsClient gps_;
    MeshtasticClient meshtastic_;
    MeshCoreClient meshcore_;
    NetworkStore networkStore_;
    StatisticsCollector statisticsCollector_;
    MessageRouter router_;
    OllamaClient ollama_;
    WorkerPool workers_;
    ResponseSender responseSender_;
    bool statisticsActive_{false};
};

}
