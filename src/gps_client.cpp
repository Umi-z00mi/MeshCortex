#include "meshcortex/gps_client.hpp"

#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <utility>

#include <nlohmann/json.hpp>

#include "meshcortex/log.hpp"

namespace meshcortex
{
namespace
{

constexpr std::size_t maxLineSize = 65536;
constexpr auto retryDelay = std::chrono::seconds(10);

}

GpsClient::GpsClient(std::string host, std::uint16_t port, FixHandler handler)
    : host_(std::move(host)),
      port_(port),
      handler_(std::move(handler))
{
}

GpsClient::~GpsClient()
{
    stop();
}

void GpsClient::start()
{
    stopping_ = false;
    thread_ = std::thread(&GpsClient::run, this);
}

void GpsClient::stop()
{
    stopping_ = true;
    if (thread_.joinable())
    {
        thread_.join();
    }
}

// A missing GPS must not stop the bot, so errors only lead to a retry.
void GpsClient::run()
{
    bool reported = false;
    while (!stopping_)
    {
        const int socket = connectToDaemon();
        if (socket >= 0)
        {
            logInfo("Connected to gpsd");
            reported = false;
            readReports(socket);
            ::close(socket);
        }
        if (!stopping_ && !reported)
        {
            logWarning("gpsd is not available, retrying");
            reported = true;
        }
        const auto retryAt = std::chrono::steady_clock::now() + retryDelay;
        while (!stopping_ && std::chrono::steady_clock::now() < retryAt)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    }
}

int GpsClient::connectToDaemon() const
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *addresses = nullptr;
    if (getaddrinfo(host_.c_str(), std::to_string(port_).c_str(), &hints,
                    &addresses) != 0)
    {
        return -1;
    }

    int result = -1;
    for (auto *address = addresses; address != nullptr && result < 0;
         address = address->ai_next)
    {
        const int candidate = ::socket(address->ai_family, address->ai_socktype,
                                       address->ai_protocol);
        if (candidate < 0)
        {
            continue;
        }
        if (::connect(candidate, address->ai_addr, address->ai_addrlen) == 0)
        {
            result = candidate;
        }
        else
        {
            ::close(candidate);
        }
    }
    freeaddrinfo(addresses);
    return result;
}

void GpsClient::readReports(int socket)
{
    timeval timeout{};
    timeout.tv_usec = 250000;
    setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

#ifdef MSG_NOSIGNAL
    constexpr int flags = MSG_NOSIGNAL;
#else
    constexpr int flags = 0;
#endif
    const std::string watch = "?WATCH={\"enable\":true,\"json\":true}\n";
    if (::send(socket, watch.data(), watch.size(), flags) !=
        static_cast<ssize_t>(watch.size()))
    {
        return;
    }

    std::string pending;
    char buffer[2048];
    while (!stopping_)
    {
        const auto received = ::recv(socket, buffer, sizeof(buffer), 0);
        if (received == 0 ||
            (received < 0 && errno != EINTR && errno != EAGAIN &&
             errno != EWOULDBLOCK))
        {
            return;
        }
        if (received < 0)
        {
            continue;
        }
        pending.append(buffer, static_cast<std::size_t>(received));
        std::size_t end = 0;
        while ((end = pending.find('\n')) != std::string::npos)
        {
            handleReport(pending.substr(0, end));
            pending.erase(0, end + 1);
        }
        if (pending.size() > maxLineSize)
        {
            return;
        }
    }
}

void GpsClient::handleReport(const std::string &line)
{
    const auto report = nlohmann::json::parse(line, nullptr, false);
    if (!report.is_object())
    {
        return;
    }
    const auto kind = report.find("class");
    if (kind == report.end() || *kind != "TPV")
    {
        return;
    }
    // Mode 2 is a 2D fix, mode 3 a 3D fix.
    const auto mode = report.find("mode");
    const auto latitude = report.find("lat");
    const auto longitude = report.find("lon");
    const bool fix = mode != report.end() && mode->is_number() &&
                     mode->get<int>() >= 2 && latitude != report.end() &&
                     latitude->is_number() && longitude != report.end() &&
                     longitude->is_number();
    if (fix != hasFix_)
    {
        hasFix_ = fix;
        logInfo(fix ? "GNSS position fix acquired" : "GNSS position fix lost");
    }
    if (fix)
    {
        handler_(latitude->get<double>(), longitude->get<double>());
    }
}

}
