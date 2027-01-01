#include "meshcortex/meshcore_client.hpp"

#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "meshcortex/log.hpp"

namespace meshcortex
{
namespace
{

// Polling also covers a lost "messages waiting" notification.
constexpr auto pollInterval = std::chrono::seconds(30);
constexpr std::size_t maxFrameSize = 512;
constexpr std::size_t recentMessageLimit = 32;
constexpr char cmdGetContacts = 0x04;
constexpr char cmdGetChannel = 0x1F;
constexpr char channelCount = 8;
// Offset and size of the name in a contact frame.
constexpr std::size_t contactNameOffset = 100;
constexpr std::size_t contactNameSize = 32;

}

MeshCoreClient::MeshCoreClient(std::string host,
                               std::uint16_t port,
                               std::uint8_t channelIndex)
    : host_(std::move(host)),
      port_(port),
      channelIndex_(channelIndex)
{
}

MeshCoreClient::~MeshCoreClient()
{
    close();
}

void MeshCoreClient::connect()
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
        throw std::runtime_error("cannot resolve MeshCore host '" + host_ +
                                 "': " + gai_strerror(lookupResult));
    }

    int lastError = 0;
    for (auto *address = addresses; address != nullptr && socket_ < 0;
         address = address->ai_next)
    {
        const int candidate = ::socket(address->ai_family,
                                       address->ai_socktype,
                                       address->ai_protocol);
        if (candidate < 0)
        {
            lastError = errno;
            continue;
        }

        timeval timeout{};
        timeout.tv_usec = 250000;
        bool ready = setsockopt(candidate, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                                sizeof(timeout)) == 0;
#ifdef __APPLE__
        int noSignal = 1;
        ready = ready && setsockopt(candidate, SOL_SOCKET, SO_NOSIGPIPE,
                                    &noSignal, sizeof(noSignal)) == 0;
#endif
        if (ready &&
            ::connect(candidate, address->ai_addr, address->ai_addrlen) == 0)
        {
            socket_ = candidate;
        }
        else
        {
            lastError = errno;
            ::close(candidate);
        }
    }
    freeaddrinfo(addresses);

    if (socket_ < 0)
    {
        throw std::runtime_error("cannot connect to MeshCore node at " +
                                 host_ + ":" + service + ": " +
                                 std::strerror(lastError));
    }
    logInfo("Connected to MeshCore node at " + host_ + ":" + service);
}

void MeshCoreClient::run(const ReceiveHandler &handler,
                         const ContactHandler &contactHandler,
                         const volatile std::sig_atomic_t &stopRequested)
{
    if (socket_ < 0)
    {
        throw std::runtime_error("MeshCore client is not connected");
    }

    std::string appStart(8, '\0');
    appStart[0] = meshcore::cmdAppStart;
    writeFrame(appStart + "MeshCortex");
    writeFrame(std::string{meshcore::cmdDeviceQuery, 3});
    backlogDrained_ = false;
    lastPollTime_ = std::chrono::steady_clock::now();
    // Names come first so that queued messages can be shown with them.
    for (char index = 0; index < channelCount; ++index)
    {
        writeFrame(std::string{cmdGetChannel, index});
    }
    requestContacts();

    std::string frame;
    while (readFrame(frame, stopRequested))
    {
        if (frame.empty())
        {
            continue;
        }
        const auto code = meshcore::byteAt(frame, 0);
        if (code == 0x83 || code == 0x04)
        {
            requestNextMessage();
        }
        else if (code == 0x12 && frame.size() >= 2 + contactNameSize)
        {
            const auto name = frame.substr(2, contactNameSize);
            contactHandler(channelAddress | meshcore::byteAt(frame, 1),
                           name.substr(0, name.find('\0')));
        }
        else if ((code == 0x03 || code == 0x8A) &&
                 frame.size() >= contactNameOffset + contactNameSize)
        {
            const auto name =
                frame.substr(contactNameOffset, contactNameSize);
            contactHandler(meshcore::readLittleEndian(frame, 1, 6),
                           name.substr(0, name.find('\0')));
        }
        else if (code == 0x80 &&
                 std::chrono::steady_clock::now() - lastContactsTime_ >=
                     std::chrono::seconds(60))
        {
            requestContacts();
        }
        else if (code == 0x0A)
        {
            backlogDrained_ = true;
        }
        else if (code == 0x01)
        {
            logWarning("MeshCore node rejected a command, error code " +
                       std::to_string(frame.size() > 1
                                          ? meshcore::byteAt(frame, 1)
                                          : 0));
        }
        else if (code == 0x07 || code == 0x08 || code == 0x10 ||
                 code == 0x11 || code == 0x1B)
        {
            const auto message = meshcore::parseTextMessage(frame);
            if (message && !isDuplicate(*message))
            {
                logDebug("Received MeshCore text message");
                handler(*message, !backlogDrained_);
            }
            requestNextMessage();
        }
    }
}

bool MeshCoreClient::isDuplicate(const meshcore::TextMessage &message)
{
    const auto key = std::to_string(message.isChannel) + ":" +
                     std::to_string(message.channel) + ":" +
                     std::to_string(message.senderPrefix) + ":" +
                     std::to_string(message.timestamp) + ":" + message.text;
    if (std::find(recentMessages_.begin(), recentMessages_.end(), key) !=
        recentMessages_.end())
    {
        return true;
    }
    recentMessages_.push_back(key);
    if (recentMessages_.size() > recentMessageLimit)
    {
        recentMessages_.pop_front();
    }
    return false;
}

void MeshCoreClient::requestNextMessage()
{
    lastPollTime_ = std::chrono::steady_clock::now();
    writeFrame(std::string{meshcore::cmdSyncNextMessage});
}

void MeshCoreClient::requestContacts()
{
    lastContactsTime_ = std::chrono::steady_clock::now();
    writeFrame(std::string{cmdGetContacts});
}

void MeshCoreClient::sendText(const std::string &text, NodeAddress destination)
{
    const auto timestamp = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
    writeFrame((destination & channelAddress) != 0
                   ? meshcore::channelTextCommand(channelIndex_, timestamp,
                                                  text)
                   : meshcore::directTextCommand(destination, timestamp,
                                                 text));
}

bool MeshCoreClient::readExact(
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
        if (std::chrono::steady_clock::now() - lastPollTime_ >= pollInterval)
        {
            requestNextMessage();
        }

        const auto received =
            ::recv(socket_, buffer + offset, length - offset, 0);
        if (received > 0)
        {
            offset += static_cast<std::size_t>(received);
        }
        else if (received == 0)
        {
            throw std::runtime_error("MeshCore node closed the TCP connection");
        }
        else if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
        {
            throw std::runtime_error("MeshCore TCP read failed: " +
                                     std::string(std::strerror(errno)));
        }
    }
    return true;
}

bool MeshCoreClient::readFrame(
    std::string &payload,
    const volatile std::sig_atomic_t &stopRequested)
{
    // Node to host: '>' followed by a little-endian 16-bit length.
    char start = 0;
    while (start != '>')
    {
        if (!readExact(&start, 1, stopRequested))
        {
            return false;
        }
    }

    std::string lengthBytes(2, '\0');
    if (!readExact(lengthBytes.data(), lengthBytes.size(), stopRequested))
    {
        return false;
    }
    const auto length = static_cast<std::size_t>(
        meshcore::readLittleEndian(lengthBytes, 0, 2));
    payload.clear();
    if (length > maxFrameSize)
    {
        logWarning("Discarded oversized MeshCore TCP frame");
        return true;
    }
    payload.resize(length);
    return readExact(payload.data(), payload.size(), stopRequested);
}

void MeshCoreClient::writeFrame(const std::string &payload)
{
    // Host to node: '<' followed by a little-endian 16-bit length.
    std::string frame{'<'};
    meshcore::appendLittleEndian(frame, payload.size(), 2);
    frame += payload;

#ifdef MSG_NOSIGNAL
    constexpr int sendFlags = MSG_NOSIGNAL;
#else
    constexpr int sendFlags = 0;
#endif
    std::lock_guard<std::mutex> lock(writeMutex_);
    std::size_t offset = 0;
    while (offset < frame.size())
    {
        const auto sent = ::send(socket_, frame.data() + offset,
                                 frame.size() - offset, sendFlags);
        if (sent > 0)
        {
            offset += static_cast<std::size_t>(sent);
        }
        else if (sent == 0 || errno != EINTR)
        {
            throw std::runtime_error("MeshCore TCP write failed: " +
                                     std::string(std::strerror(errno)));
        }
    }
}

void MeshCoreClient::close()
{
    if (socket_ >= 0)
    {
        ::shutdown(socket_, SHUT_RDWR);
        ::close(socket_);
        socket_ = -1;
    }
}

}
