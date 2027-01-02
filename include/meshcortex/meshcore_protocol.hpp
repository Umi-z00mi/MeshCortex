#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

// MeshCore companion protocol: the subset used by MeshCortex.
namespace meshcortex::meshcore
{

constexpr char cmdAppStart = 0x01;
constexpr char cmdSendText = 0x02;
constexpr char cmdSendChannelText = 0x03;
constexpr char cmdSyncNextMessage = 0x0A;
constexpr char cmdDeviceQuery = 0x16;

struct TextMessage
{
    bool isChannel{false};
    std::uint8_t channel{0};
    std::uint64_t senderPrefix{0}; // direct messages only
    std::uint32_t timestamp{0};
    std::string text;
    std::optional<float> snr; // version 3 frames only
    int hops{-1};             // -1 for a direct route
};

// A contact of the node, or a channel (then only address and name are set).
struct Contact
{
    std::uint64_t address{0};
    std::string name;
    std::uint8_t type{0};
    std::uint32_t lastAdvert{0};
    double latitude{0};
    double longitude{0};
};

inline std::uint8_t byteAt(const std::string &data, std::size_t index)
{
    return static_cast<std::uint8_t>(data[index]);
}

inline std::uint64_t readLittleEndian(const std::string &data,
                                      std::size_t offset,
                                      std::size_t length)
{
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < length; ++index)
    {
        value |= static_cast<std::uint64_t>(byteAt(data, offset + index))
                 << (8 * index);
    }
    return value;
}

inline void appendLittleEndian(std::string &data,
                               std::uint64_t value,
                               std::size_t length)
{
    for (std::size_t index = 0; index < length; ++index)
    {
        data.push_back(static_cast<char>((value >> (8 * index)) & 0xFF));
    }
}

// Returns plain text messages only; channel text is "sender: message".
inline std::optional<TextMessage> parseTextMessage(const std::string &frame)
{
    if (frame.empty())
    {
        return std::nullopt;
    }
    const auto code = byteAt(frame, 0);
    const bool isContact = code == 0x07 || code == 0x10;
    const bool isChannel = code == 0x08 || code == 0x11;
    if (!isContact && !isChannel)
    {
        return std::nullopt;
    }

    // Version 3 frames carry SNR and two reserved bytes after the code.
    std::size_t offset = (code == 0x10 || code == 0x11) ? 4 : 1;
    const std::size_t addressLength = isContact ? 6 : 1;
    if (frame.size() < offset + addressLength + 6)
    {
        return std::nullopt;
    }

    TextMessage message;
    message.isChannel = isChannel;
    if (isContact)
    {
        message.senderPrefix = readLittleEndian(frame, offset, 6);
    }
    else
    {
        message.channel = byteAt(frame, offset);
    }
    if (code == 0x10 || code == 0x11)
    {
        message.snr = static_cast<std::int8_t>(byteAt(frame, 1)) / 4.0F;
    }
    // The upper two bits of the path length hold the path hash size.
    const auto pathLength = byteAt(frame, offset + addressLength);
    message.hops = pathLength == 0xFF ? -1 : pathLength & 0x3F;
    offset += addressLength + 1;
    if (byteAt(frame, offset) != 0)
    {
        return std::nullopt;
    }
    ++offset;
    message.timestamp =
        static_cast<std::uint32_t>(readLittleEndian(frame, offset, 4));
    message.text = frame.substr(offset + 4);
    return message;
}

inline std::optional<Contact> parseContact(const std::string &frame)
{
    if (frame.size() < 144)
    {
        return std::nullopt;
    }
    const auto coordinate = [&frame](std::size_t offset)
    {
        return static_cast<std::int32_t>(
                   readLittleEndian(frame, offset, 4)) /
               1e6;
    };
    Contact contact;
    contact.address = readLittleEndian(frame, 1, 6);
    contact.type = byteAt(frame, 33);
    const auto name = frame.substr(100, 32);
    contact.name = name.substr(0, name.find('\0'));
    contact.lastAdvert =
        static_cast<std::uint32_t>(readLittleEndian(frame, 132, 4));
    contact.latitude = coordinate(136);
    contact.longitude = coordinate(140);
    return contact;
}

inline std::string directTextCommand(std::uint64_t prefix,
                                     std::uint32_t timestamp,
                                     const std::string &text)
{
    std::string command{cmdSendText, 0, 0};
    appendLittleEndian(command, timestamp, 4);
    appendLittleEndian(command, prefix, 6);
    return command + text;
}

inline std::string channelTextCommand(std::uint8_t channel,
                                      std::uint32_t timestamp,
                                      const std::string &text)
{
    std::string command{cmdSendChannelText, 0, static_cast<char>(channel)};
    appendLittleEndian(command, timestamp, 4);
    return command + text;
}

}
