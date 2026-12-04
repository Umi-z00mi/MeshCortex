#include "meshcortex/meshtastic_client.hpp"

#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#ifdef __APPLE__
#include <sys/socket.h>
#endif

#include "meshtastic/mesh.pb.h"
#include "meshtastic/portnums.pb.h"
#include "meshcortex/log.hpp"

namespace meshcortex
{

namespace
{

constexpr auto heartbeatInterval = std::chrono::minutes(5);

std::mt19937 createPacketIdGenerator()
{
    std::random_device randomDevice;
    std::seed_seq seed{randomDevice(), randomDevice(), randomDevice(),
                       randomDevice()};
    return std::mt19937(seed);
}

}

MeshtasticClient::MeshtasticClient(std::string host,
                                   std::uint16_t port,
                                   std::uint8_t channelIndex)
    : host_(std::move(host)),
      port_(port),
      channelIndex_(channelIndex),
      packetIdGenerator_(createPacketIdGenerator())
{
}

MeshtasticClient::~MeshtasticClient()
{
    close();
}

void MeshtasticClient::connect()
{
    if (socket_ >= 0)
    {
        return;
    }

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo *addresses = nullptr;
    const auto service = std::to_string(port_);
    const int lookupResult =
        getaddrinfo(host_.c_str(), service.c_str(), &hints, &addresses);
    if (lookupResult != 0)
    {
        throw std::runtime_error("cannot resolve Meshtastic host '" + host_ +
                                 "': " + gai_strerror(lookupResult));
    }

    int connectedSocket = -1;
    int lastError = 0;
    for (auto *address = addresses; address != nullptr; address = address->ai_next)
    {
        const int candidate =
            ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
        if (candidate < 0)
        {
            lastError = errno;
            continue;
        }

        timeval timeout{};
        timeout.tv_sec = 0;
        timeout.tv_usec = 250000;
        if (setsockopt(candidate, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                       sizeof(timeout)) != 0)
        {
            lastError = errno;
            ::close(candidate);
            continue;
        }
#ifdef __APPLE__
        int noSignal = 1;
        if (setsockopt(candidate, SOL_SOCKET, SO_NOSIGPIPE, &noSignal,
                       sizeof(noSignal)) != 0)
        {
            lastError = errno;
            ::close(candidate);
            continue;
        }
#endif

        if (::connect(candidate, address->ai_addr, address->ai_addrlen) == 0)
        {
            connectedSocket = candidate;
            break;
        }

        lastError = errno;
        ::close(candidate);
    }

    freeaddrinfo(addresses);
    if (connectedSocket < 0)
    {
        throw std::runtime_error("cannot connect to meshtasticd at " + host_ +
                                 ":" + service + ": " +
                                 std::strerror(lastError));
    }

    socket_ = connectedSocket;
    logInfo("Connected to meshtasticd at " + host_ + ":" + service);
}

void MeshtasticClient::run(
    const ReceiveHandler &handler,
    const volatile std::sig_atomic_t &stopRequested)
{
    NodeInfoHandler nodeInfoHandler;
    run(handler, nodeInfoHandler, stopRequested);
}

void MeshtasticClient::run(
    const ReceiveHandler &handler,
    const NodeInfoHandler &nodeInfoHandler,
    const volatile std::sig_atomic_t &stopRequested)
{
    if (socket_ < 0)
    {
        throw std::runtime_error("Meshtastic client is not connected");
    }

    sendConfigRequest();
    lastHeartbeatTime_ = std::chrono::steady_clock::now();
    logInfo("Requested Meshtastic node configuration");

    while (stopRequested == 0)
    {
        std::string payload;
        if (!readFrame(payload, stopRequested))
        {
            break;
        }
        if (payload.empty())
        {
            continue;
        }
        meshtastic::FromRadio message;
        if (!message.ParseFromArray(payload.data(),
                                    static_cast<int>(payload.size())))
        {
            logWarning("Discarded invalid Meshtastic protobuf frame");
            continue;
        }

        if (message.has_my_info())
        {
            myNodeNumber_.store(message.my_info().my_node_num());
            hasMyNodeNumber_.store(true);
            logInfo("Meshtastic node identity received");
        }

        if (message.has_node_info())
        {
            const auto &nodeInfo = message.node_info();
            if (nodeInfoHandler)
            {
                nodeInfoHandler(nodeInfo);
            }

            std::string name;
            if (nodeInfo.has_user())
            {
                name = nodeInfo.user().long_name();
                if (name.empty())
                {
                    name = nodeInfo.user().short_name();
                }
            }

            std::lock_guard<std::mutex> lock(nodeNamesMutex_);
            if (name.empty())
            {
                nodeNames_.erase(nodeInfo.num());
            }
            else
            {
                nodeNames_[nodeInfo.num()] = std::move(name);
            }
        }

        if (message.has_packet())
        {
            const auto &packet = message.packet();
            std::ostringstream packetLog;
            packetLog << "Received Meshtastic packet id=0x" << std::hex
                      << packet.id() << " from=" << formatNodeNumber(packet.from())
                      << " to=" << formatNodeNumber(packet.to());
            logDebug(packetLog.str());
            handler(packet, myNodeNumber_.load());
        }
    }
}

bool MeshtasticClient::readByte(
    unsigned char &value,
    const volatile std::sig_atomic_t &stopRequested)
{
    char byte = 0;
    if (!readExact(&byte, 1, stopRequested))
    {
        return false;
    }
    value = static_cast<unsigned char>(byte);
    return true;
}

bool MeshtasticClient::readExact(
    char *buffer,
    std::size_t length,
    const volatile std::sig_atomic_t &stopRequested)
{
    std::size_t offset = 0;
    while (offset < length)
    {
        if (stopRequested != 0)
        {
            return false;
        }

        sendHeartbeatIfDue();

        const auto received =
            ::recv(socket_, buffer + offset, length - offset, 0);
        if (received > 0)
        {
            offset += static_cast<std::size_t>(received);
            continue;
        }
        if (received == 0)
        {
            throw std::runtime_error("meshtasticd closed the TCP connection");
        }
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
        {
            continue;
        }
        throw std::runtime_error("Meshtastic TCP read failed: " +
                                 std::string(std::strerror(errno)));
    }
    return true;
}

bool MeshtasticClient::readFrame(
    std::string &payload,
    const volatile std::sig_atomic_t &stopRequested)
{
    bool foundStartByte = false;
    unsigned char byte = 0;
    while (stopRequested == 0)
    {
        if (!readByte(byte, stopRequested))
        {
            return false;
        }
        if (foundStartByte && byte == 0xC3)
        {
            break;
        }
        foundStartByte = byte == 0x94;
    }
    if (stopRequested != 0)
    {
        return false;
    }

    char lengthBytes[2]{};
    if (!readExact(lengthBytes, sizeof(lengthBytes), stopRequested))
    {
        return false;
    }

    const auto length = static_cast<std::size_t>(
        (static_cast<unsigned char>(lengthBytes[0]) << 8) |
        static_cast<unsigned char>(lengthBytes[1]));
    if (length == 0)
    {
        return true;
    }
    if (length > 512)
    {
        logWarning("Discarded oversized Meshtastic TCP frame");
        return true;
    }

    payload.resize(length);
    return readExact(payload.data(), payload.size(), stopRequested);
}

std::string MeshtasticClient::formatNodeNumber(std::uint32_t nodeNumber) const
{
    std::ostringstream formatted;
    formatted << "0x" << std::hex << nodeNumber;

    std::lock_guard<std::mutex> lock(nodeNamesMutex_);
    const auto name = nodeNames_.find(nodeNumber);
    if (name != nodeNames_.end())
    {
        formatted << " {" << name->second << "}";
    }
    return formatted.str();
}

std::uint32_t MeshtasticClient::nextPacketId()
{
    std::lock_guard<std::mutex> lock(packetIdMutex_);
    std::uint32_t packetId = 0;
    while (packetId == 0)
    {
        packetId = packetIdGenerator_();
    }
    return packetId;
}

void MeshtasticClient::sendHeartbeatIfDue()
{
    const auto now = std::chrono::steady_clock::now();
    if (now - lastHeartbeatTime_ < heartbeatInterval)
    {
        return;
    }

    meshtastic::ToRadio message;
    message.mutable_heartbeat()->set_nonce(nextHeartbeatNonce_++);
    sendToRadio(message);
    lastHeartbeatTime_ = now;
    logDebug("Sent Meshtastic heartbeat");
}

void MeshtasticClient::sendConfigRequest()
{
    meshtastic::ToRadio message;
    message.set_want_config_id(1);
    logDebug("Sending Meshtastic node configuration request");
    sendToRadio(message);
}

void MeshtasticClient::sendText(const std::string &text,
                                std::uint32_t destination)
{
    if (!hasMyNodeNumber_.load())
    {
        throw std::runtime_error("Meshtastic node identity is not available yet");
    }

    meshtastic::ToRadio message;
    auto *packet = message.mutable_packet();
    packet->set_from(myNodeNumber_.load());
    packet->set_to(destination);
    packet->set_channel(channelIndex_);
    packet->set_id(nextPacketId());
    packet->set_want_ack(true);

    auto *data = packet->mutable_decoded();
    data->set_portnum(meshtastic::TEXT_MESSAGE_APP);
    data->set_payload(text);
    std::ostringstream packetLog;
    packetLog << "Sending Meshtastic text packet id=0x" << std::hex
              << packet->id() << " to=" << formatNodeNumber(destination)
              << " (" << std::dec << text.size() << " text bytes)";
    logDebug(packetLog.str());
    sendToRadio(message);
}

void MeshtasticClient::sendToRadio(const meshtastic::ToRadio &message)
{
    std::string payload;
    if (!message.SerializeToString(&payload))
    {
        throw std::runtime_error("failed to serialize Meshtastic ToRadio message");
    }
    logDebug("Sending Meshtastic TCP frame (" +
             std::to_string(payload.size()) + " protobuf bytes)");
    writeFrame(payload);
}

void MeshtasticClient::writeFrame(const std::string &payload)
{
    if (payload.empty() || payload.size() > 512)
    {
        throw std::runtime_error("Meshtastic frame size must be in the range 1..512");
    }

    std::string frame;
    frame.reserve(payload.size() + 4);
    frame.push_back(static_cast<char>(0x94));
    frame.push_back(static_cast<char>(0xC3));
    frame.push_back(static_cast<char>((payload.size() >> 8) & 0xFF));
    frame.push_back(static_cast<char>(payload.size() & 0xFF));
    frame.append(payload);

    std::lock_guard<std::mutex> lock(writeMutex_);
    std::size_t offset = 0;
    while (offset < frame.size())
    {
#ifdef MSG_NOSIGNAL
        constexpr int sendFlags = MSG_NOSIGNAL;
#else
        constexpr int sendFlags = 0;
#endif
        const auto sent = ::send(socket_, frame.data() + offset,
                                 frame.size() - offset, sendFlags);
        if (sent > 0)
        {
            offset += static_cast<std::size_t>(sent);
            continue;
        }
        if (sent == 0)
        {
            throw std::runtime_error("Meshtastic TCP connection closed while writing");
        }
        if (sent < 0 && errno == EINTR)
        {
            continue;
        }
        throw std::runtime_error("Meshtastic TCP write failed: " +
                                 std::string(std::strerror(errno)));
    }
}

void MeshtasticClient::close()
{
    if (socket_ >= 0)
    {
        ::shutdown(socket_, SHUT_RDWR);
        ::close(socket_);
        socket_ = -1;
    }
}

}
