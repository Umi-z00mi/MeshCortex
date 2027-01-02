#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace meshcortex
{

// Reads position fixes from gpsd in a background thread.
class GpsClient
{
public:
    using FixHandler = std::function<void(double latitude, double longitude)>;

    GpsClient(std::string host, std::uint16_t port, FixHandler handler);
    ~GpsClient();

    GpsClient(const GpsClient &) = delete;
    GpsClient &operator=(const GpsClient &) = delete;

    void start();
    void stop();

private:
    void run();
    int connectToDaemon() const;
    void readReports(int socket);
    void handleReport(const std::string &line);

    std::string host_;
    std::uint16_t port_;
    FixHandler handler_;
    bool hasFix_{false};
    std::atomic<bool> stopping_{false};
    std::thread thread_;
};

}
