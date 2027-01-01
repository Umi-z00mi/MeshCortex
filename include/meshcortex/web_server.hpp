#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

#include "meshcortex/message_log.hpp"

namespace meshcortex
{

// Minimal read-only HTTP page with the message history.
class WebServer
{
public:
    WebServer(MessageLog &log,
              std::string bindAddress,
              std::uint16_t port,
              std::string password);
    ~WebServer();

    WebServer(const WebServer &) = delete;
    WebServer &operator=(const WebServer &) = delete;

    void start();
    void stop();

private:
    void serve();
    void handleClient(int client);
    std::string page();

    MessageLog &log_;
    std::string bindAddress_;
    std::uint16_t port_;
    std::string authorization_;
    int socket_{-1};
    std::atomic<bool> stopping_{false};
    std::thread thread_;
};

}
